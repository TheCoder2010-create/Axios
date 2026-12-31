#include "axios/core/cli.hpp"

#include <exception>
#include <iostream>

int main(int argc, char* argv[]) {
    try {
        return axios::core::CliApp::run(argc, argv);
    } catch (const std::exception& ex) {
        std::cerr << "Fatal error: " << ex.what() << '\n';
        return 1;
    } catch (...) {
        std::cerr << "Fatal unknown error\n";
        return 1;
    }
}
