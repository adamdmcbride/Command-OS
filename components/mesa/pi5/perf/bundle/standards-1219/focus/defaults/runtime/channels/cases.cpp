// SPDX-License-Identifier: MIT
// Test the offline receipt verifier against fresh independent base64 output.
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

namespace {
using std::string;
void save(const char *path, const string &data) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.exceptions(std::ios::badbit | std::ios::failbit);
    file.write(data.data(), data.size());
    file.close();
}
string read(const string &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("fixture missing");
    return {std::istreambuf_iterator<char>(file), {}};
}
void run(const char *exe, const char *mode, const char *expected, int status) {
    pid_t pid = fork();
    if (pid == 0) {
        execl(exe, exe, mode, "log", "out", "err", "words.bin", expected, (char *)nullptr);
        _exit(127);
    }
    int result;
    if (pid < 0 || waitpid(pid, &result, 0) != pid || !WIFEXITED(result) || WEXITSTATUS(result) != status)
        throw std::runtime_error("unexpected exit");
}
}

int main(int argc, char **argv) {
    if (argc != 4 || (string(argv[2]) != "host" && string(argv[2]) != "rt") ||
        !std::filesystem::is_empty(".")) return 2;
    const bool host = string(argv[2]) == "host";
    string words = read(argv[3]);
    if (words.size() != (host ? 655360u : 7680u)) return 2;
    const string out = "READY\n", err = "probe=1\n";
    save("out", out);
    save("err", err);
    save("words.bin", words);
    // macOS and GNU base64 both support stdin with no arguments.
    auto frame = [](const char *key) {
        const char *cmd = string(key)=="out" ? "base64 <out >encoded" :
                          string(key)=="err" ? "base64 <err >encoded" :
                          "base64 <words.bin >encoded";
        if (std::system(cmd)) throw std::runtime_error("base64 failed");
        string line = string("CHANNEL ") + key + " ";
        for (char c : read("encoded")) if (c!='\n') line += c;
        return line + "\n";
    };
    auto a = frame("out"), b = frame("err"), c = frame("words.bin");
    string log = a + b + c;
    unsigned accepted = 0, refused = 0;
    auto test = [&](const string &data, bool good=false) {
        save("log", data);
        run(argv[1], argv[2], argv[3], good ? 0 : 1);
        if (good) ++accepted; else ++refused;
    };
    test("START\n" + log + "DONE\n", true);
    test(b + a + c);
    test(log + c);
    test(a + c);
    test(a + "OTHER\n" + b + c);
    test(log.substr(0, 4096));
    test(log.substr(0, log.size()-1));
    test(log + "CHANNEL unknown AA==\n");
    test(a + b + c.substr(0, c.size()-2) + "!\n");
    test(a + b + c.substr(0, 120) + "\n" + c.substr(120));
    test(a + b + c.substr(0, 120) + char(0) + c.substr(121));
    if (host) {
        test(log.substr(0, 32768));
        // The last input byte is followed by four zero pad bits.
        const string alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        auto &last = c.at(c.size() - 4);
        last = alphabet.at(alphabet.find(last) + 1);
        test(a + b + c);
        c = frame("words.bin");
    }
    save("words.bin", words.substr(1));
    test(log);
    save("words.bin", words + "!");
    test(log);
    words[words.size()/2] ^= 1;
    save("words.bin", words);
    test(a + b + frame("words.bin"));
    words[words.size()/2] ^= 1;
    save("words.bin", words);
    save("out", string(32767, 'A') + "\n");
    test(frame("out") + b + c);
    save("out", string(32766, 'A') + "\n");
    test(frame("out") + b + c, true);
    std::cout << "TRANSPORT " << argv[2] << " accepted=" << accepted << " refused=" << refused << '\n';
}
