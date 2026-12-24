// Thư viện chuẩn C++ chạy qua libstdc++-6.dll riêng: thử nạp DLL, TLS, ngoại lệ, luồng, hệ thống tệp. Kết quả phải giống bản Linux.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <map>
#include <numeric>
#include <random>
#include <regex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#ifdef HAVE_ZLIB
#include <zlib.h>
#endif
int main() {
    std::map<std::string, int> m; std::istringstream in("a b c a b a vigil engine vigil"); for (std::string w; in >> w;) m[w]++;
    for (auto &[k, v] : m) std::cout << k << '=' << v << ' '; std::cout << '\n';
    std::regex r("(\\w+)@(\\w+)\\.com"); std::smatch s; std::string t = "mail: abc@xyz.com!"; if (std::regex_search(t, s, r)) std::cout << s[1] << " at " << s[2] << '\n';
    std::mt19937_64 g(42); std::vector<double> v(100000); std::uniform_real_distribution<double> d(-1, 1); for (auto &x : v) x = d(g);
    std::sort(v.begin(), v.end()); std::cout.precision(17); std::cout << v.front() << ' ' << v.back() << ' ' << std::accumulate(v.begin(), v.end(), 0.0) << '\n';
    std::vector<std::future<long>> f; for (int i = 0; i < 6; i++) f.push_back(std::async(std::launch::async, [i] { long s = 0; for (long k = 0; k < 200000; k++) s += k * i % 7; return s; }));
    long z = 0; for (auto &x : f) z += x.get(); std::cout << z << '\n';
    std::atomic<int> n{0}; { std::vector<std::thread> p; for (int i = 0; i < 4; i++) p.emplace_back([&] { for (int k = 0; k < 50000; k++) n++; }); for (auto &x : p) x.join(); } std::cout << n << '\n';
    namespace fs = std::filesystem; fs::create_directories("tam/a/b"); std::ofstream("tam/a/b/x.txt") << "xin chao\n"; int c = 0; for (auto &e : fs::recursive_directory_iterator("tam")) c += e.is_regular_file() ? 100 : 1; std::cout << c << ' ' << fs::file_size("tam/a/b/x.txt") - (fs::path::preferred_separator == L'\\' ? 1 : 0) << ' ' << fs::remove_all("tam") << '\n';
    try { std::vector<int> q(3); q.at(5); } catch (const std::out_of_range &e) { std::cout << "bat duoc " << (e.what()[0] == 'v') << '\n'; }
#ifdef HAVE_ZLIB
    std::string big(300000, 'q'); for (size_t i = 0; i < big.size(); i += 7) big[i] = char('a' + i % 26); uLongf cl = compressBound(big.size()); std::vector<Bytef> cb(cl); compress2(cb.data(), &cl, (const Bytef *)big.data(), big.size(), 9);
    std::vector<Bytef> ub(big.size()); uLongf ul = ub.size(); int e = uncompress(ub.data(), &ul, cb.data(), cl); std::cout << "zlib " << e << ' ' << cl << ' ' << (std::equal(ub.begin(), ub.end(), big.begin())) << ' ' << crc32(0, cb.data(), cl) << '\n';
#endif
    auto a = std::chrono::steady_clock::now(); std::this_thread::sleep_for(std::chrono::milliseconds(20)); auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - a).count(); std::cout << (ms >= 19 && ms < 100) << '\n';
}
