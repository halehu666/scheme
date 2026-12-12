#include "Expander.h"
#include "Exception.h"

namespace Expander {
    struct Expander::Impl {
        // TODO Expander: design persistent macro, definition-section and hygiene state.
    };

    Expander::Expander() : impl_(std::make_unique<Impl>()) {}
    Expander::~Expander() = default;
    Expander::Expander(Expander&&) noexcept = default;
    Expander& Expander::operator=(Expander&&) noexcept = default;

    std::optional<Datum_Utility::Datum>
    Expander::expand_top_level(const Datum_Utility::Datum&)
    {
        // TODO Expander: use impl_ to expand one datum or record a macro definition.
        throw SchemeException::Expander_Error("Expander implementation is incomplete");
    }

    void Expander::register_aliases(Frame::CompileEnv&) const
    {
        // TODO Expander: register definition-site aliases from impl_ in the compile environment.
        throw SchemeException::Expander_Error("Expander alias registration is incomplete");
    }
}
