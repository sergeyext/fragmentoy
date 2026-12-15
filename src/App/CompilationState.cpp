#include "CompilationState.hpp"


namespace Ftoy::App
{
bool isCompilationBusy(const CompilationState state)
{
    return state == CompilationState::Pending || state == CompilationState::Running;
}
}
