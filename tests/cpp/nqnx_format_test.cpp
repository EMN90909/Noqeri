#include "nqnx.hpp"
#include <cassert>
#include <iostream>

using namespace noe;

int main() {
    const auto manifest = NqonParser(R"(
        name = Noqeri
        version = "0.1.5.3"
        features { tide = true precision = [fp16 fp32] }
    )", "test.nqon").parse();
    assert(manifest.isObject());
    assert(manifest.asObject().values.at("name").asString() == "Noqeri");
    assert(manifest.asObject().values.at("features").asObject().values.at("tide").asBool());
    assert(NqonParser("leading = 01").parse().asObject().values.at("leading").asString() == "01");
    try { NqonParser("name = one\nname = two").parse(); assert(false); }
    catch (const NqonParseError& error) { assert(error.line() == 2); }

    const std::vector<std::uint8_t> packed{0b10110001, 0b00000011};
    BitPackedReader bits(packed);
    assert(bits.readBits(1) == 1);
    assert(bits.readBits(3) == 0b000);
    assert(bits.readBits(5) == 0b11011);
    assert(bits.readBits(3) == 0b001);
    assert(bits.bitsRemaining() == 4);

    NqnxBuilder builder;
    builder.add(NqnxSectionKind::Tide, {0x01, 0x02}, 1);
    builder.add(NqnxSectionKind::DynamicPrecision, packed, 2, 0, 8);
    const auto image = builder.finish(0x4e514e58u, 7, 1);
    NqnxReader reader(image);
    assert((reader.header().magic == std::array<char, 4>{'N', 'Q', 'N', 'X'}));
    assert(reader.header().flags & NqnxHasTide);
    assert(reader.header().flags & NqnxHasDynamicPrecision);
    assert(reader.sections().size() == 2);
    assert(reader.section(NqnxSectionKind::Tide).size == 2);
    assert(reader.bitPacked(NqnxSectionKind::DynamicPrecision).readBits(8) == 0b10110001);

    auto corrupt = image;
    corrupt[reader.sections().front().offset] ^= 0x80;
    try { NqnxReader invalid(corrupt); (void)invalid; assert(false); }
    catch (const NqnxError&) {}
    std::cout << "NQON/F2/G1 format tests passed\n";
}
