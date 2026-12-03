#include <exception>
#include <iostream>

#include "app/Application.hpp"


int main()
{
    try
    {
        app::runApplication();
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
