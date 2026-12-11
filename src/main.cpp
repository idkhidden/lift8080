#include "lifter.hpp"

#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

std::vector<std::uint8_t> parsehex(const std::string& text) 
{
    std::string digits;
    for (const unsigned char character : text) 
    {
        if (std::isxdigit(character)) 
        {
            digits.push_back(static_cast<char>(character));
        } else if (!std::isspace(character) && character != ',' &&
                   character != ':' && character != '_') {
            throw std::invalid_argument("invalid character in hex byte sequence");
        }
    }

    if (digits.size() % 2 != 0) 
    {
        throw std::invalid_argument("hex byte sequence must contain pairs of digits");
    }

    std::vector<std::uint8_t> bytes;
    bytes.reserve(digits.size() / 2);
    for (std::size_t i = 0; i < digits.size(); i += 2) 
    {
        bytes.push_back(static_cast<std::uint8_t>(
            std::stoul(digits.substr(i, 2), nullptr, 16)));
    }
    return bytes;
}

std::vector<std::uint8_t> readfile(const std::string& path) 
{
    std::ifstream input(path);
    if (!input) 
    {
        throw std::runtime_error("could not open input file: " + path);
    }

    const std::string text{
        std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    if (input.bad()) 
    {
        throw std::runtime_error("failed while reading input file: " + path);
    }
    return parsehex(text);
}

std::string output(const std::string& input) 
{
    auto path = std::filesystem::path(input);
    path.replace_extension(".ll");
    return path.string();
}

void lift(const std::string& input_path) 
{
    const auto bytes = readfile(input_path);
    const auto output_path = output(input_path);

    if (std::filesystem::absolute(input_path).lexically_normal() ==
        std::filesystem::absolute(output_path).lexically_normal()) 
        {
        throw std::invalid_argument("output file must not overwrite the input");
    }

    std::ofstream file(output_path);
    if (!file) 
    {
        throw std::runtime_error("could not open output file: " + output_path);
    }

    file << i8080::liftir(bytes);
    if (!file) 
    {
        throw std::runtime_error("failed while writing output");
    }
}

} 

int main(int argc, char** argv) {
    try {
        if (argc != 2) 
        {
            throw std::invalid_argument("lift8080 bytes.hex");
        }
        lift(argv[1]);
    } catch (const std::exception& error) 
    {
        std::cerr << "lift8080: " << error.what() << '\n';
        return 1;
    }

    return 0;
}
