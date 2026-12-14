#include "runtime_file_image_fixture.inc"
#include <fstream>
#include <iterator>

extern "C" bool esp_elf_validate_file(const uint8_t*, size_t);

static std::vector<uint8_t> readBytes(const char* path) {
    std::ifstream file(path, std::ios::binary);
    assert(file);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

int main(int argc, char** argv) {
    assert(argc == 3);
    inherited_raw_image_main();
    for (unsigned encoded = 0; encoded < 2; ++encoded) {
        Source source;
        source.data = readBytes(argv[encoded + 1]);
        RuntimeFileSources::Entry entry{"/active", &source.files};
        RuntimeFileSources sources(&entry, 1);
        Context context;
        RuntimeFileImage image;
        assert(image.read(RuntimeFileView(&sources, "/active"), "/active/image.elf", hooks(context)));
        assert(image.size == source.data.size());
        assert(!memcmp(image.bytes, source.data.data(), image.size));
        assert(esp_elf_validate_file(image.bytes, image.size) == !encoded);
        assert(source.closes == 1 && !source.files.retained());
        free(image.bytes);
    }
    puts("Actual legacy Runtime reader/validator: canonical Viewer accepted; its RTEIMG1 representation rejected PASS");
}
