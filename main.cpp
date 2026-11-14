#include "server.h"

#include <algorithm>
#include <charconv>
#include <exception>
#include <iostream>
#include <limits>
#include <string_view>
#include <thread>


bool parse_number(std::string_view str, int *value, int maximum){
    auto [end, error] = std::from_chars(str.data(), str.data() + str.size(), *value);

    return error == std::errc {} && end == str.data() + str.size() &&
        *value > 0 && *value <= maximum;
}


int main(int argc, char *argv[]){
    int port {5050};
    int capacity {1024};
    int cores = static_cast<int>(std::min(32u, std::max(1u, std::thread::hardware_concurrency())));

    if (argc > 4 ||
        (argc > 1 && !parse_number(argv[1], &port, 65535)) ||
        (argc > 2 && !parse_number(argv[2], &capacity, std::numeric_limits<int>::max())) ||
        (argc > 3 && !parse_number(argv[3], &cores, 256))){
        std::cerr << "Usage: " << argv[0] << " [port] [capacity] [workers]\n";
        return 1;
    }

    try{
        return run_server(port, capacity, static_cast<unsigned int>(cores));
    }
    catch (const std::exception& error){
        std::cerr << error.what() << "\n";
        return 1;
    }
}
