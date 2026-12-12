#pragma once

#include <functional>

template <typename SignatureType>
using PFunction = std::function<SignatureType>;
