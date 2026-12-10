#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace i8080 {

struct Instruction 
{
    std::uint16_t address;
    std::vector<std::uint8_t> bytes;
    std::string mnemonic;
    std::string operands;
};

class DecodeError : public std::runtime_error 
{
public:
    DecodeError(std::size_t offset, std::size_t required, std::size_t available);

    [[nodiscard]] std::size_t offset() const noexcept { return offset_; }
    [[nodiscard]] std::size_t required() const noexcept { return required_; }
    [[nodiscard]] std::size_t available() const noexcept { return available_; }

private:
    std::size_t offset_;
    std::size_t required_;
    std::size_t available_;
};

[[nodiscard]] std::vector<Instruction> disassemble(
    std::span<const std::uint8_t> bytes,
    std::uint16_t baseaddr = 0);

[[nodiscard]] std::string formatinstr(const Instruction& instruction);

} 
