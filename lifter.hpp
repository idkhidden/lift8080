#pragma once

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>

namespace i8080 
{

class LiftError : public std::runtime_error 
{
public:
    using std::runtime_error::runtime_error;
};

[[nodiscard]] std::string liftir(std::span<const std::uint8_t> bytes, std::uint16_t baseaddr = 0);

} 
