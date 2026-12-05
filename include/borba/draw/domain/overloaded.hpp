#pragma once

namespace borba::draw::domain {

/// One callable made of several lambdas, for `std::visit` over a closed variant: a missing
/// alternative does not compile.
template <class... Visitors> struct Overloaded : Visitors... {
    using Visitors::operator()...;
};

} // namespace borba::draw::domain
