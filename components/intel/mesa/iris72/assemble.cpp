// Reassemble one logged compute shader with the same SPIRV-Tools as CTS.
// Verify every disassembled instruction and numeric ID. The generator metadata
// can differ, so this is a pipeline probe, not a byte-for-byte module capture.
#include <spirv-tools/libspirv.hpp>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

int main(int argc, char **argv) try {
    if (argc != 3) throw std::runtime_error("usage: assemble results.qpa shader.spv");
    std::ifstream file(argv[1]);
    std::string qpa(std::istreambuf_iterator<char>(file), {});
    const std::string start = "<SpirVAssemblySource>", end = "</SpirVAssemblySource>";
    const auto pos = qpa.find(start), stop = qpa.find(end);
    if (pos == std::string::npos || stop == std::string::npos || stop <= pos + start.size() ||
        pos != qpa.rfind(start) || stop != qpa.rfind(end))
        throw std::runtime_error("expected one assembly listing");
    auto text = qpa.substr(pos + start.size(), stop - pos - start.size());
    const auto first = text.find("OpCapability");
    if (first == std::string::npos || text.find("; Version: 1.4\n") >= first)
        throw std::runtime_error("unexpected assembly version");
    text.erase(0, first);
    for (size_t i = 0; (i = text.find("&quot;", i)) != std::string::npos; ++i)
        text.replace(i, 6, "\"");

    spvtools::SpirvTools tools(SPV_ENV_VULKAN_1_1_SPIRV_1_4);
    tools.SetMessageConsumer([](spv_message_level_t, const char *, const spv_position_t &p, const char *msg) {
        std::cerr << p.line << ' ' << msg << '\n';
    });
    std::vector<uint32_t> code;
    std::string rebuilt;
    if (!tools.Assemble(text, &code, SPV_TEXT_TO_BINARY_OPTION_PRESERVE_NUMERIC_IDS) ||
        !tools.Validate(code) ||
        !tools.Disassemble(code, &rebuilt, SPV_BINARY_TO_TEXT_OPTION_NO_HEADER) || rebuilt != text)
        throw std::runtime_error("assembly, Vulkan validation or instruction comparison failed");
    std::ofstream out(argv[2], std::ios::binary);
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.write(reinterpret_cast<const char *>(code.data()), code.size() * sizeof(uint32_t));
    out.close();
    std::cout << argv[2] << " words=" << code.size() << " validated=1 same_instructions=1\n";
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
