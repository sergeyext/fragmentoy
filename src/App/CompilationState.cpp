#include "CompilationState.hpp"


namespace Ftoy::App
{
bool isCompilationBusy(const CompilationState state)
{
    return state == CompilationState::Pending || state == CompilationState::Running;
}

void CompilationOutput::complete(const bool success, const std::string& diagnostic)
{
    text = success ? "Compilation succeeded" : "Compilation failed";
    if (!diagnostic.empty())
        text += "\n\n" + diagnostic;
    if (!success)
        open = true;
}
}
