#include "disassembler.hpp"
#include "lifter.hpp"

#include <array>
#include <bit>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <llvm/IR/BasicBlock.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Intrinsics.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Transforms/Utils/PromoteMemToReg.h>

namespace i8080 
{
namespace 
{

class Generator 
{
public:
    Generator(std::span<const std::uint8_t> bytes, std::uint16_t baseaddr)
        : instruction(disassemble(bytes, baseaddr)),
          llvmmodule(std::make_unique<llvm::Module>("i8080", llvmcontext)),
          ir(llvmcontext),
          i1(llvm::Type::getInt1Ty(llvmcontext)),
          i8(llvm::Type::getInt8Ty(llvmcontext)),
          i16(llvm::Type::getInt16Ty(llvmcontext)),
          i32(llvm::Type::getInt32Ty(llvmcontext)) {}

    std::string run() 
    {
        if (instruction.size() > 65536) 
        {
            throw LiftError("an 8080 address space can contain at most 65536 bytes");
        }

        createfunc();
        createbasicblock();
        translate();
        llvm::DominatorTree dominators(*function);
        llvm::PromoteMemToReg(statealloca, dominators);

        std::string diagnostic;
        llvm::raw_string_ostream erroroutput(diagnostic);

        if (llvm::verifyModule(*llvmmodule, &erroroutput)) 
        {
            erroroutput.flush();
            throw LiftError("generated invalid LLVM IR: " + diagnostic);
        }

        std::string output;
        llvm::raw_string_ostream iroutput(output);
        llvmmodule->print(iroutput, nullptr);
        iroutput.flush();
        return output;
    }

private:
    static constexpr unsigned int A = 0;
    static constexpr unsigned int B = 1;
    static constexpr unsigned int C = 2;
    static constexpr unsigned int D = 3;
    static constexpr unsigned int E = 4;
    static constexpr unsigned int H = 5;
    static constexpr unsigned int L = 6;
    static constexpr unsigned int F = 7;
    static constexpr unsigned int SP = 8;
    static constexpr unsigned int PC = 9;
    static constexpr unsigned int INTERRUPTS = 10;
    static constexpr unsigned int HALTED = 11;

    llvm::ConstantInt* c8(std::uint8_t value) const 
    {
        return llvm::ConstantInt::get(i8, value);
    }

    llvm::ConstantInt* c16(std::uint16_t value) const 
    {
        return llvm::ConstantInt::get(i16, value);
    }

    llvm::Value* loadstate(unsigned int index) 
    {
        return ir.CreateLoad(statealloca[index]->getAllocatedType(), statealloca[index]);
    }

    void storestate(unsigned int index, llvm::Value* value) 
    {
        ir.CreateStore(value, statealloca[index]);
    }

    llvm::Value* readreg(unsigned int index) 
    {
        if (index == 6) 
        {
            return loadmemory(readpair(2));
        }
        return loadstate(std::array<unsigned int, 8>{B, C, D, E, H, L, 6, A}[index]);
    }

    void writereg(unsigned int index, llvm::Value* value) 
    {
        if (index == 6) 
        {
            storememory(readpair(2), value);
            return;
        }
        const std::array<unsigned int, 8> state{B, C, D, E, H, L, 6, A};
        storestate(state[index], value);
    }

    llvm::Value* readpair(unsigned int index) 
    {
        if (index == 3) 
        {
            return loadstate(SP);
        }
        const std::array<unsigned int, 4> highstate{B, D, H, SP};
        const auto high = ir.CreateZExt(loadstate(highstate[index]), i16);
        const auto low = ir.CreateZExt(loadstate(highstate[index] + 1), i16);
        return ir.CreateOr(ir.CreateShl(high, c16(8)), low);
    }

    void writepair(unsigned int index, llvm::Value* value) 
    {
        if (index == 3) 
        {
            storestate(SP, value);
            return;
        }
        const std::array<unsigned int, 3> highstate{B, D, H};
        const auto high = ir.CreateTrunc(ir.CreateLShr(value, c16(8)), i8);
        const auto low = ir.CreateTrunc(value, i8);
        storestate(highstate[index], high);
        storestate(highstate[index] + 1, low);
    }

    llvm::Value* readstackpair(unsigned int index) 
    {
        if (index == 3) {

            const auto accumulator = ir.CreateZExt(loadstate(A), i16);
            const auto flags = ir.CreateZExt(loadstate(F), i16);
            return ir.CreateOr(ir.CreateShl(accumulator, c16(8)), flags);
        }
        return readpair(index);
    }

    void writestackpair(unsigned int index, llvm::Value* value) 
    {
        if (index == 3) {
            storestate(A, ir.CreateTrunc(ir.CreateLShr(value, c16(8)), i8));
            storestate(F, ir.CreateTrunc(value, i8));
            return;
        }
        writepair(index, value);
    }

    llvm::Value* loadmemory(llvm::Value* address) 
    {
        auto* offset = ir.CreateZExt(address, i32);
        auto* pointer = ir.CreateGEP(i8, memarg, offset);
        return ir.CreateLoad(i8, pointer);
    }

    void storememory(llvm::Value* address, llvm::Value* value) 
    {
        auto* offset = ir.CreateZExt(address, i32);
        auto* pointer = ir.CreateGEP(i8, memarg, offset);
        ir.CreateStore(value, pointer);
    }

    llvm::Value* loadflags() 
    {
        return loadstate(F);
    }

    llvm::Value* flag(std::uint8_t mask) 
    {
        auto* selected = ir.CreateAnd(loadflags(), c8(mask));
        return ir.CreateICmpNE(selected, c8(0));
    }

    llvm::Value* boolflag(llvm::Value* value, std::uint8_t mask) {
        auto* widened = ir.CreateZExt(value, i8);
        return ir.CreateShl(widened, c8(static_cast<std::uint8_t>(std::countr_zero(mask))));
    }

    llvm::Value* parity(llvm::Value* value) 
    {
        auto* popcount = llvm::Intrinsic::getOrInsertDeclaration(
            llvmmodule.get(), llvm::Intrinsic::ctpop, {i8});
        auto* count = ir.CreateCall(popcount, {value});
        return ir.CreateICmpEQ(ir.CreateAnd(count, c8(1)), c8(0));
    }

    void setarithmeticflags(llvm::Value* result,llvm::Value* carry,llvm::Value* auxcarry) 
        {
        auto* sign = ir.CreateICmpNE(ir.CreateAnd(result, c8(0x80)), c8(0));
    
        auto* zero = ir.CreateICmpEQ(result, c8(0));
        llvm::Value* flags = c8(0x02);
        for (const auto& [condition, mask] :
             std::array<std::pair<llvm::Value*, std::uint8_t>, 5>{
                
                 std::pair{sign, std::uint8_t{0x80}},
                 std::pair{zero, std::uint8_t{0x40}},
                 std::pair{auxcarry, std::uint8_t{0x10}},
                 std::pair{parity(result), std::uint8_t{0x04}},
                 std::pair{carry, std::uint8_t{0x01}}}) {
            flags = ir.CreateOr(flags, boolflag(condition, mask));
        }
        storestate(F, flags);
    }

    void setcarry(llvm::Value* carry) 
    {
        auto* oldflag = loadflags();
        auto* preserved = ir.CreateAnd(oldflag, c8(0xFE));
        storestate(F, ir.CreateOr(preserved, boolflag(carry, 0x01)));
    }

    llvm::Value* condition(unsigned int index) 
    {
        switch (index) 
        {
        case 0: return ir.CreateNot(flag(0x40)); // NZ
        case 1: return flag(0x40);                    // Z
        case 2: return ir.CreateNot(flag(0x01)); // NC
        case 3: return flag(0x01);                    // C
        case 4: return ir.CreateNot(flag(0x04)); // PO
        case 5: return flag(0x04);                    // PE
        case 6: return ir.CreateNot(flag(0x80)); // P
        default: return flag(0x80);                    // M
        }
    }

    void directjmp(std::uint16_t address) 
    {
        storestate(PC, c16(address));
        const auto target = blocks.find(address);
        if (target == blocks.end()) 
        {
            ir.CreateBr(exit);
        } 
        else 
        {
            ir.CreateBr(target->second);
        }
    }

    void indirectjmp(llvm::Value* address) 
    {
        storestate(PC, address);
        auto* dispatch = ir.CreateSwitch(address, exit, blocks.size());
        for (const auto& [targetaddr, block] : blocks) 
        {
            dispatch->addCase(c16(targetaddr), block);
        }
    }

    void conditionjmp(
        llvm::Value* conditionval,
        const std::function<void()>& ontrue,
        const std::function<void()>& onfalse) 
        {
        auto* trueblock = llvm::BasicBlock::Create(llvmcontext, "taken", function);
        auto* falseblock = llvm::BasicBlock::Create(llvmcontext, "not_taken", function);
        ir.CreateCondBr(conditionval, trueblock, falseblock);

        ir.SetInsertPoint(trueblock);
        ontrue();
        ir.SetInsertPoint(falseblock);
        onfalse();
    }

    void pushword(llvm::Value* value) 
    {
        auto* sp = loadstate(SP);
        auto* highaddr = ir.CreateSub(sp, c16(1));
        auto* high = ir.CreateTrunc(ir.CreateLShr(value, c16(8)), i8);
        storememory(highaddr, high);
        auto* lowaddr = ir.CreateSub(highaddr, c16(1));
        storememory(lowaddr, ir.CreateTrunc(value, i8));
        storestate(SP, lowaddr);
    }

    llvm::Value* popword() 
    {
        auto* sp = loadstate(SP);
        auto* low = loadmemory(sp);
        auto* highaddr = ir.CreateAdd(sp, c16(1));
        auto* high = loadmemory(highaddr);
        storestate(SP, ir.CreateAdd(sp, c16(2)));
        return ir.CreateOr(
            ir.CreateShl(ir.CreateZExt(high, i16), c16(8)),
            ir.CreateZExt(low, i16));
    }

    llvm::Value* immword(const Instruction& instruction) 
    {
        return c16(static_cast<std::uint16_t>(
            static_cast<std::uint16_t>(instruction.bytes[1]) |
            (static_cast<std::uint16_t>(instruction.bytes[2]) << 8U)));
    }

    void liftalu(unsigned int operation, llvm::Value* operand) 
    {
        auto* accumulator = loadstate(A);
        llvm::Value* result = nullptr;
        llvm::Value* carry = nullptr;
        llvm::Value* auxiliary = nullptr;

        if (operation <= 3) 
        {
            const bool subtract = operation >= 2;
            auto* carry_in = operation == 1 || operation == 3
                ? ir.CreateZExt(flag(0x01), i16)
                : llvm::ConstantInt::get(i16, 0);
            auto* left = ir.CreateZExt(accumulator, i16);
            auto* right = ir.CreateZExt(operand, i16);

            if (subtract) 
            {
                right = ir.CreateAdd(right, carry_in);
                auto* difference = ir.CreateSub(left, right);
                result = ir.CreateTrunc(difference, i8);
                carry = ir.CreateICmpULT(left, right);
                auto* left_nibble = ir.CreateAnd(left, c16(0x0F));
                auto* right_nibble = ir.CreateAdd(
                    ir.CreateAnd(ir.CreateZExt(operand, i16), c16(0x0F)),
                    carry_in);
                auxiliary = ir.CreateICmpULT(left_nibble, right_nibble);
            } 
            else 
            {
                auto* sum = ir.CreateAdd(ir.CreateAdd(left, right), carry_in);
                result = ir.CreateTrunc(sum, i8);
                carry = ir.CreateICmpUGT(sum, c16(0xFF));
                auto* nibble_sum = ir.CreateAdd(
                    ir.CreateAdd(
                        ir.CreateAnd(left, c16(0x0F)),
                        ir.CreateAnd(right, c16(0x0F))),
                    carry_in);
                auxiliary = ir.CreateICmpUGT(nibble_sum, c16(0x0F));
            }
        } 
        else 
        {
            switch (operation) 
            {
            case 4:
                result = ir.CreateAnd(accumulator, operand);
                carry = llvm::ConstantInt::getFalse(llvmcontext);
                auxiliary = llvm::ConstantInt::getTrue(llvmcontext);
                break;
            case 5:
                result = ir.CreateXor(accumulator, operand);
                carry = llvm::ConstantInt::getFalse(llvmcontext);
                auxiliary = llvm::ConstantInt::getFalse(llvmcontext);
                break;
            case 6:
                result = ir.CreateOr(accumulator, operand);
                carry = llvm::ConstantInt::getFalse(llvmcontext);
                auxiliary = llvm::ConstantInt::getFalse(llvmcontext);
                break;
            default:
                result = ir.CreateSub(accumulator, operand);
                auto* wideleft = ir.CreateZExt(accumulator, i16);
                auto* wideright = ir.CreateZExt(operand, i16);
                carry = ir.CreateICmpULT(wideleft, wideright);
                auxiliary = ir.CreateICmpULT(
                    ir.CreateAnd(wideleft, c16(0x0F)),
                    ir.CreateAnd(wideright, c16(0x0F)));
                break;
            }
        }

        setarithmeticflags(result, carry, auxiliary);
        if (operation != 7) 
        {
            storestate(A, result);
        }
    }

    void liftinc(unsigned int index, bool decrement) 
    {
        auto* oldval = readreg(index);
        auto* result = decrement
            ? ir.CreateSub(oldval, c8(1))
            : ir.CreateAdd(oldval, c8(1));
        auto* auxiliary = decrement
            ? ir.CreateICmpEQ(
                  ir.CreateAnd(oldval, c8(0x0F)), c8(0))
            : ir.CreateICmpEQ(
                  ir.CreateAnd(oldval, c8(0x0F)), c8(0x0F));
        setarithmeticflags(result, flag(0x01), auxiliary);
        writereg(index, result);
    }

    void liftrotate(std::uint8_t opcode) 
    {
        auto* accumulator = loadstate(A);
        llvm::Value* result = nullptr;
        llvm::Value* carry = nullptr;
        switch (opcode) 
        {
        case 0x07:
            carry = ir.CreateICmpNE(
                ir.CreateAnd(accumulator, c8(0x80)), c8(0));
            result = ir.CreateOr(
                ir.CreateShl(accumulator, c8(1)),
                ir.CreateLShr(accumulator, c8(7)));
            break;
        case 0x0F:
            carry = ir.CreateICmpNE(
                ir.CreateAnd(accumulator, c8(1)), c8(0));
            result = ir.CreateOr(
                ir.CreateLShr(accumulator, c8(1)),
                ir.CreateShl(accumulator, c8(7)));
            break;
        case 0x17: {
            carry = ir.CreateICmpNE(
                ir.CreateAnd(accumulator, c8(0x80)), c8(0));
            auto* old_carry = ir.CreateZExt(flag(0x01), i8);
            result = ir.CreateOr(
                ir.CreateShl(accumulator, c8(1)), old_carry);
            break;
        }
        default: 
        {
            carry = ir.CreateICmpNE(
                ir.CreateAnd(accumulator, c8(1)), c8(0));
            auto* old_carry = ir.CreateShl(
                ir.CreateZExt(flag(0x01), i8), c8(7));
            result = ir.CreateOr(
                ir.CreateLShr(accumulator, c8(1)), old_carry);
            break;
        }
        }
        storestate(A, result);
        setcarry(carry);
    }

    void liftdaa() 
    {
        auto* accumulator = loadstate(A);
        auto* oldflag = loadflags();
        auto* low_digit = ir.CreateAnd(accumulator, c8(0x0F));
        auto* low_adjust = ir.CreateOr(
            ir.CreateICmpUGT(low_digit, c8(9)),
            ir.CreateICmpNE(ir.CreateAnd(oldflag, c8(0x10)), c8(0)));
        auto* high_adjust = ir.CreateOr(
            ir.CreateICmpUGT(accumulator, c8(0x99)),
            ir.CreateICmpNE(ir.CreateAnd(oldflag, c8(1)), c8(0)));
        auto* correction = ir.CreateOr(
            ir.CreateSelect(low_adjust, c8(0x06), c8(0)),
            ir.CreateSelect(high_adjust, c8(0x60), c8(0)));
        auto* sum = ir.CreateAdd(
            ir.CreateZExt(accumulator, i16),
            ir.CreateZExt(correction, i16));
        auto* result = ir.CreateTrunc(sum, i8);
        auto* carry = ir.CreateOr(
            high_adjust, ir.CreateICmpUGT(sum, c16(0xFF)));
        auto* auxiliary = ir.CreateICmpUGT(
            ir.CreateAdd(
                ir.CreateZExt(low_digit, i16),
                ir.CreateAnd(
                    ir.CreateZExt(correction, i16), c16(0x0F))),
            c16(0x0F));
        storestate(A, result);
        setarithmeticflags(result, carry, auxiliary);
    }

    void liftinstructions(const Instruction& instruction) 
    {
        const auto opcode = instruction.bytes[0];
        const auto next = static_cast<std::uint16_t>(
            instruction.address + instruction.bytes.size());
        const auto immediate = instruction.bytes.size() > 1
            ? c8(instruction.bytes[1])
            : nullptr;

        if (opcode >= 0x40 && opcode <= 0x7F) 
        {
            if (opcode == 0x76) 
            {
                storestate(PC, c16(next));
                storestate(HALTED, c8(1));
                ir.CreateBr(exit);
            } else 
            {
                const auto destination = (opcode >> 3U) & 7U;
                const auto source = opcode & 7U;
                writereg(destination, readreg(source));
                directjmp(next);
            }
            return;
        }

        if (opcode >= 0x80 && opcode <= 0xBF) 
        {
            liftalu((opcode >> 3U) & 7U, readreg(opcode & 7U));
            directjmp(next);
            return;
        }

        if ((opcode & 0xCFU) == 0x01U) 
        {
            writepair((opcode >> 4U) & 3U, immword(instruction));
        } else if ((opcode & 0xCFU) == 0x03U) 
        {
            const auto index = (opcode >> 4U) & 3U;
            writepair(index, ir.CreateAdd(readpair(index), c16(1)));
        } else if ((opcode & 0xCFU) == 0x0BU) 
        {
            const auto index = (opcode >> 4U) & 3U;
            writepair(index, ir.CreateSub(readpair(index), c16(1)));
        } else if ((opcode & 0xCFU) == 0x09U) 
        {
            auto* left = ir.CreateZExt(readpair(2), i32);
            auto* right = ir.CreateZExt(readpair((opcode >> 4U) & 3U), i32);
            auto* sum = ir.CreateAdd(left, right);
            writepair(2, ir.CreateTrunc(sum, i16));
            auto* carry = ir.CreateICmpUGT(sum, llvm::ConstantInt::get(i32, 0xFFFF));
            setcarry(carry);
        } else if ((opcode & 0xC7U) == 0x04U) 
        {
            liftinc((opcode >> 3U) & 7U, false);
        } else if ((opcode & 0xC7U) == 0x05U) 
        {
            liftinc((opcode >> 3U) & 7U, true);
        } else if ((opcode & 0xC7U) == 0x06U) 
        {
            writereg((opcode >> 3U) & 7U, immediate);
        } else if ((opcode & 0xC7U) == 0xC6U) 
        {
            liftalu((opcode >> 3U) & 7U, immediate);
        } else if ((opcode & 0xC7U) == 0xC7U) 
        {
            pushword(c16(next));
            directjmp(static_cast<std::uint16_t>(opcode & 0x38U));
            return;
        } else if ((opcode & 0xC7U) == 0xC0U) 
        {
            const auto cond = condition((opcode >> 3U) & 7U);
            conditionjmp(cond, [this]() {
                indirectjmp(popword());
            }, [this, next]() {
                directjmp(next);
            });
            return;
        } else if ((opcode & 0xC7U) == 0xC2U) 
        {
            const auto target = static_cast<std::uint16_t>(
                static_cast<std::uint16_t>(instruction.bytes[1]) |
                (static_cast<std::uint16_t>(instruction.bytes[2]) << 8U));
            const auto cond = condition((opcode >> 3U) & 7U);
            conditionjmp(cond, [this, target]() {
                directjmp(target);
            }, [this, next]() {
                directjmp(next);
            });
            return;
        } else if ((opcode & 0xC7U) == 0xC4U) 
        {
            const auto target = static_cast<std::uint16_t>(
                static_cast<std::uint16_t>(instruction.bytes[1]) |
                (static_cast<std::uint16_t>(instruction.bytes[2]) << 8U));
            const auto cond = condition((opcode >> 3U) & 7U);
            conditionjmp(cond, [this, target, next]() {
                pushword(c16(next));
                directjmp(target);
            }, [this, next]() {
                directjmp(next);
            });
            return;
        } else if ((opcode & 0xCFU) == 0xC1U) 
        {
            writestackpair((opcode >> 4U) & 3U, popword());
        } else if ((opcode & 0xCFU) == 0xC5U) {
            pushword(readstackpair((opcode >> 4U) & 3U));
        } else 
        {
            switch (opcode) {
            case 0x00:
                break;
            case 0x02:
            case 0x12:
                storememory(readpair(opcode == 0x02 ? 0 : 1), loadstate(A));
                break;
            case 0x07:
            case 0x0F:
            case 0x17:
            case 0x1F:
                liftrotate(opcode);
                break;
            case 0x0A:
            case 0x1A:
                storestate(A, loadmemory(readpair(opcode == 0x0A ? 0 : 1)));
                break;
            case 0x22: 
            {
                auto* address = immword(instruction);
                auto* hl = readpair(2);
                storememory(address, ir.CreateTrunc(hl, i8));
                storememory(
                    ir.CreateAdd(address, c16(1)),
                    ir.CreateTrunc(ir.CreateLShr(hl, c16(8)), i8));
                break;
            }
            case 0x27:
                liftdaa();
                break;
            case 0x2A: {
                auto* address = immword(instruction);
                auto* low = loadmemory(address);
                auto* high = loadmemory(ir.CreateAdd(address, c16(1)));
                writepair(2, ir.CreateOr(
                    ir.CreateShl(ir.CreateZExt(high, i16), c16(8)),
                    ir.CreateZExt(low, i16)));
                break;
            }
            case 0x2F:
                storestate(A, ir.CreateNot(loadstate(A)));
                break;
            case 0x32:
                storememory(immword(instruction), loadstate(A));
                break;
            case 0x37:
                setcarry(llvm::ConstantInt::getTrue(llvmcontext));
                break;
            case 0x3A:
                storestate(A, loadmemory(immword(instruction)));
                break;
            case 0x3F:
                setcarry(ir.CreateNot(flag(1)));
                break;
            case 0xC3:
                directjmp(static_cast<std::uint16_t>(
                    static_cast<std::uint16_t>(instruction.bytes[1]) |
                    (static_cast<std::uint16_t>(instruction.bytes[2]) << 8U)));
                return;
            case 0xC9:
                indirectjmp(popword());
                return;
            case 0xCD:
                pushword(c16(next));
                directjmp(static_cast<std::uint16_t>(
                    static_cast<std::uint16_t>(instruction.bytes[1]) |
                    (static_cast<std::uint16_t>(instruction.bytes[2]) << 8U)));
                return;
            case 0xD3: 
            {
                auto out = llvmmodule->getOrInsertFunction(
                    "i8080_out",
                    llvm::FunctionType::get(
                        llvm::Type::getVoidTy(llvmcontext), {i8, i8}, false));
                ir.CreateCall(out, {immediate, loadstate(A)});
                break;
            }
            case 0xDB: 
            {
                auto in = llvmmodule->getOrInsertFunction(
                    "i8080_in",
                    llvm::FunctionType::get(i8, {i8}, false));
                storestate(A, ir.CreateCall(in, {immediate}));
                break;
            }
            case 0xE3: 
            {
                auto* sp = loadstate(SP);
                auto* low_offset = ir.CreateZExt(sp, i32);
                auto* high_offset = ir.CreateZExt(
                    ir.CreateAdd(sp, c16(1)), i32);
                auto* low_pointer = ir.CreateGEP(i8, memarg, low_offset);
                auto* high_pointer = ir.CreateGEP(i8, memarg, high_offset);
                auto* old_low = ir.CreateLoad(i8, low_pointer);
                auto* old_high = ir.CreateLoad(i8, high_pointer);
                ir.CreateStore(loadstate(L), low_pointer);
                ir.CreateStore(loadstate(H), high_pointer);
                storestate(L, old_low);
                storestate(H, old_high);
                break;
            }
            case 0xE9:
                indirectjmp(readpair(2));
                return;
            case 0xEB: 
            {
                auto* old_de = readpair(1);
                auto* old_hl = readpair(2);
                writepair(1, old_hl);
                writepair(2, old_de);
                break;
            }
            case 0xF3:
                storestate(INTERRUPTS, c8(0));
                break;
            case 0xF9:
                storestate(SP, readpair(2));
                break;
            case 0xFB:
                storestate(INTERRUPTS, c8(1));
                break;
            default:
                throw LiftError(
                    "undocumented opcode " +
                    std::to_string(static_cast<unsigned int>(opcode)) +
                    " at address " + std::to_string(instruction.address));
            }
        }

        directjmp(next);
    }

    void createfunc() 
    {
        const std::array<llvm::Type*, 12> state
            {i8, i8, i8, i8, i8, i8, i8, i8, i16, i16, i8, i8};
        statetype = llvm::StructType::create(llvmcontext, state, "i8080.state");
        auto* stateptr = llvm::PointerType::getUnqual(llvmcontext);
        auto* byteptr = llvm::PointerType::getUnqual(llvmcontext);
        auto* functiontype = llvm::FunctionType::get(
            llvm::Type::getVoidTy(llvmcontext), {stateptr, byteptr}, false);
        function = llvm::Function::Create(
            functiontype, llvm::Function::ExternalLinkage, "i8080_start", llvmmodule.get());
        statearg = function->getArg(0);
        statearg->setName("state");
        memarg = function->getArg(1);
        memarg->setName("memory");
        entry = llvm::BasicBlock::Create(llvmcontext, "entry", function);
        exit = llvm::BasicBlock::Create(llvmcontext, "exit", function);

        ir.SetInsertPoint(entry);
        for (unsigned int index = 0; index < state.size(); ++index) 
        {
            statealloca[index] = ir.CreateAlloca(state[index], nullptr, "state.alloca");
            auto* input = ir.CreateStructGEP(statetype, statearg, index);
            ir.CreateStore(ir.CreateLoad(state[index], input), statealloca[index]);
        }

        ir.SetInsertPoint(exit);
        for (unsigned int index = 0; index < state.size(); ++index) 
        {
            auto* output = ir.CreateStructGEP(statetype, statearg, index);
            ir.CreateStore(loadstate(index), output);
        }
        ir.CreateRetVoid();
    }

    void createbasicblock() 
    {
        for (const auto& instruction : instruction) 
        {
            auto* block = llvm::BasicBlock::Create(
                llvmcontext, "bb_" + addrstring(instruction.address), function);
            blocks.emplace(instruction.address, block);
        }
    }

    static std::string addrstring(std::uint16_t address) 
    {
        return std::to_string(address);
    }

    void translate() 
    {
        ir.SetInsertPoint(entry);
        if (instruction.empty()) 
        {
            ir.CreateBr(exit);
            return;
        }

        storestate(PC, c16(instruction.front().address));
        storestate(HALTED, c8(0));
        ir.CreateBr(blocks.at(instruction.front().address));

        for (const auto& instruction : instruction) 
        {
            ir.SetInsertPoint(blocks.at(instruction.address));
            liftinstructions(instruction);
        }
    }

    std::vector<Instruction> instruction;
    llvm::LLVMContext llvmcontext;
    std::unique_ptr<llvm::Module> llvmmodule;
    llvm::IRBuilder<> ir;
    llvm::IntegerType* i1;
    llvm::IntegerType* i8;
    llvm::IntegerType* i16;
    llvm::IntegerType* i32;
    llvm::StructType* statetype = nullptr;
    std::array<llvm::AllocaInst*, 12> statealloca{};
    llvm::Function* function = nullptr;
    llvm::Value* statearg = nullptr;
    llvm::Value* memarg = nullptr;
    llvm::BasicBlock* entry = nullptr;
    llvm::BasicBlock* exit = nullptr;
    std::map<std::uint16_t, llvm::BasicBlock*> blocks;
};

} 

std::string liftir(
    std::span<const std::uint8_t> bytes,
    std::uint16_t baseaddr) 
    {
    return Generator(bytes, baseaddr).run();
}

} 
