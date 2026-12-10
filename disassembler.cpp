#include "disassembler.hpp"

#include <array>
#include <iomanip>
#include <sstream>
#include <utility>

namespace i8080 {
namespace {

constexpr std::array<const char*, 8> registers{"B", "C", "D", "E", "H", "L", "M", "A"};
constexpr std::array<const char*, 4> registerpairs{"B", "D", "H", "SP"};
constexpr std::array<const char*, 4> stackpairs{"B", "D", "H", "PSW"};
constexpr std::array<const char*, 8> conditions{"NZ", "Z", "NC", "C", "PO", "PE", "P", "M"};
constexpr std::array<const char*, 8> alu{"ADD", "ADC", "SUB", "SBB", "ANA", "XRA", "ORA", "CMP"};
constexpr std::array<const char*, 8> immalu{"ADI", "ACI", "SUI", "SBI", "ANI", "XRI", "ORI", "CPI"};

struct DecodedInstruction 
{
    std::string mnemonic;
    std::string operands;
};

enum class FixedOperand { None, Byte, Word, B, D, StackPair };

struct FixedOpcode {
    std::uint8_t opcode;
    const char* mnemonic;
    FixedOperand operand = FixedOperand::None;
    std::uint8_t index = 0;
};

constexpr std::array nooperands
{
    std::pair{std::uint8_t{0x00}, "NOP"}, std::pair{std::uint8_t{0x07}, "RLC"}, std::pair{std::uint8_t{0x0F}, "RRC"},
    std::pair{std::uint8_t{0x17}, "RAL"}, std::pair{std::uint8_t{0x1F}, "RAR"}, std::pair{std::uint8_t{0x27}, "DAA"},
    std::pair{std::uint8_t{0x2F}, "CMA"}, std::pair{std::uint8_t{0x37}, "STC"}, std::pair{std::uint8_t{0x3F}, "CMC"},
    std::pair{std::uint8_t{0xC9}, "RET"}, std::pair{std::uint8_t{0xE3}, "XTHL"}, std::pair{std::uint8_t{0xE9}, "PCHL"},
    std::pair{std::uint8_t{0xEB}, "XCHG"}, std::pair{std::uint8_t{0xF3}, "DI"}, std::pair{std::uint8_t{0xF9}, "SPHL"},
    std::pair{std::uint8_t{0xFB}, "EI"}
};
constexpr std::array fixedoperands
{
    FixedOpcode{0x02, "STAX", FixedOperand::B}, FixedOpcode{0x0A, "LDAX", FixedOperand::B},
    FixedOpcode{0x12, "STAX", FixedOperand::D}, FixedOpcode{0x1A, "LDAX", FixedOperand::D},
    FixedOpcode{0x22, "SHLD", FixedOperand::Word}, FixedOpcode{0x2A, "LHLD", FixedOperand::Word},
    FixedOpcode{0x32, "STA", FixedOperand::Word}, FixedOpcode{0x3A, "LDA", FixedOperand::Word},
    FixedOpcode{0xC1, "POP", FixedOperand::StackPair, 0}, FixedOpcode{0xC3, "JMP", FixedOperand::Word},
    FixedOpcode{0xC5, "PUSH", FixedOperand::StackPair, 0}, FixedOpcode{0xCD, "CALL", FixedOperand::Word},
    FixedOpcode{0xD1, "POP", FixedOperand::StackPair, 1}, FixedOpcode{0xD3, "OUT", FixedOperand::Byte},
    FixedOpcode{0xD5, "PUSH", FixedOperand::StackPair, 1}, FixedOpcode{0xDB, "IN", FixedOperand::Byte},
    FixedOpcode{0xE1, "POP", FixedOperand::StackPair, 2}, FixedOpcode{0xE5, "PUSH", FixedOperand::StackPair, 2},
    FixedOpcode{0xF1, "POP", FixedOperand::StackPair, 3}, FixedOpcode{0xF5, "PUSH", FixedOperand::StackPair, 3}
};

std::string hex(std::uint16_t value, int width) 
{
    std::ostringstream output;
    output << std::uppercase << std::hex << std::setfill('0') << std::setw(width)
           << static_cast<unsigned int>(value) << 'H';
    return output.str();
}

std::size_t instrlength(std::uint8_t opcode) 
{
    
    if ((opcode & 0xCFU) == 0x01U ||
        (opcode & 0xC7U) == 0xC2U ||
        (opcode & 0xC7U) == 0xC4U ||
        opcode == 0x22U || opcode == 0x2AU || opcode == 0x32U ||
        opcode == 0x3AU || opcode == 0xC3U || opcode == 0xCDU) 
        {
        return 3;
    }

    if ((opcode & 0xC7U) == 0x06U ||
        (opcode & 0xC7U) == 0xC6U ||
        opcode == 0xD3U || opcode == 0xDBU) 
        {
        return 2;
    }

    return 1;
}

DecodedInstruction decodeinstr(
    std::uint8_t opcode,
    std::span<const std::uint8_t> bytes) {
    const auto byte = bytes.size() > 1 ? bytes[1] : std::uint8_t{0};
    const auto word = bytes.size() > 2
        ? static_cast<std::uint16_t>(bytes[1] | (bytes[2] << 8U))
        : std::uint16_t{0};

    if (opcode >= 0x40U && opcode <= 0x7FU)
        return opcode == 0x76U
            ? DecodedInstruction{"HLT", {}}
            : DecodedInstruction{"MOV", std::string(registers[(opcode >> 3U) & 7U]) +
                                  ", " + registers[opcode & 7U]};
    if (opcode >= 0x80U && opcode <= 0xBFU)
        return {alu[(opcode >> 3U) & 7U], registers[opcode & 7U]};

    const auto pair = (opcode >> 4U) & 3U;
    const auto reg = (opcode >> 3U) & 7U;
    if ((opcode & 0xCFU) == 0x01U) return {"LXI", std::string(registerpairs[pair]) + ", " + hex(word, 4)};
    if ((opcode & 0xCFU) == 0x03U) return {"INX", registerpairs[pair]};
    if ((opcode & 0xCFU) == 0x0BU) return {"DCX", registerpairs[pair]};
    if ((opcode & 0xCFU) == 0x09U) return {"DAD", registerpairs[pair]};
    if ((opcode & 0xC7U) == 0x04U) return {"INR", registers[reg]};
    if ((opcode & 0xC7U) == 0x05U) return {"DCR", registers[reg]};
    if ((opcode & 0xC7U) == 0x06U) return {"MVI", std::string(registers[reg]) + ", " + hex(byte, 2)};
    if ((opcode & 0xC7U) == 0xC7U) return {"RST", std::to_string((opcode >> 3U) & 7U)};
    if ((opcode & 0xC7U) == 0xC6U) return {immalu[reg], hex(byte, 2)};
    if ((opcode & 0xC7U) == 0xC2U) return {"J" + std::string(conditions[reg]), hex(word, 4)};
    if ((opcode & 0xC7U) == 0xC4U) return {"C" + std::string(conditions[reg]), hex(word, 4)};
    if ((opcode & 0xC7U) == 0xC0U) return {"R" + std::string(conditions[reg]), {}};

    for (const auto& [value, mnemonic] : nooperands) 
    {
        if (opcode == value) return {mnemonic, {}};
    }
    for (const auto& fixed : fixedoperands) 
    {
        if (opcode != fixed.opcode) continue;

        switch (fixed.operand) 
        {
        case FixedOperand::Byte: return {fixed.mnemonic, hex(byte, 2)};
        case FixedOperand::Word: return {fixed.mnemonic, hex(word, 4)};
        case FixedOperand::B: return {fixed.mnemonic, "B"};
        case FixedOperand::D: return {fixed.mnemonic, "D"};
        case FixedOperand::StackPair: return {fixed.mnemonic, stackpairs[fixed.index]};
        case FixedOperand::None: return {fixed.mnemonic, {}};
        }
    }
    return {"DB", hex(opcode, 2)};
}

} // namespace

DecodeError::DecodeError(
    std::size_t offset,
    std::size_t required,
    std::size_t available)
    : std::runtime_error(
          "truncated instruction at byte offset " + std::to_string(offset) +
          ": needs " + std::to_string(required) + " byte(s), has " +
          std::to_string(available)),
      offset_(offset),
      required_(required),
      available_(available) {}

std::vector<Instruction> disassemble(
    std::span<const std::uint8_t> bytes,
    std::uint16_t baseaddr) 
    {
    std::vector<Instruction> instructions;
    std::size_t offset = 0;

    while (offset < bytes.size()) {
        const auto opcode = bytes[offset];
        const auto length = instrlength(opcode);
        const auto available = bytes.size() - offset;
        if (available < length) {
            throw DecodeError(offset, length, available);
        }

        const auto instruction_bytes = bytes.subspan(offset, length);
        auto decoded = decodeinstr(opcode, instruction_bytes);
        instructions.push_back({
            static_cast<std::uint16_t>(baseaddr + offset),
            std::vector<std::uint8_t>(
                instruction_bytes.begin(), instruction_bytes.end()),
            std::move(decoded.mnemonic),
            std::move(decoded.operands)});
        offset += length;
    }

    return instructions;
}

std::string formatinstr(const Instruction& instruction) 
{
    std::ostringstream output;
    output << std::uppercase << std::hex << std::setfill('0') << std::setw(4)
           << static_cast<unsigned int>(instruction.address) << ": ";

    for (const auto byte : instruction.bytes) {
        output << std::setw(2) << static_cast<unsigned int>(byte) << ' ';
    }
    for (std::size_t i = instruction.bytes.size(); i < 3; ++i) 
    {
        output << "   ";
    }

    output << ' ' << instruction.mnemonic;
    if (!instruction.operands.empty()) 
    {
        output << ' ' << instruction.operands;
    }
    return output.str();
}

} 
