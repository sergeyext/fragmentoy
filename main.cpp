#include <exception>
#include <iostream>

#include "app/Application.hpp"


int main(int argc, char* argv[])
{
    try
    {
        app::runApplication(argc > 1 ? argv[1] : nullptr);
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
