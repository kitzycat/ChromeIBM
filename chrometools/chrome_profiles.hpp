#pragma once
#include "chrome_dom_data.hpp"
#include "chrome_dom_extra.hpp"

namespace chrome_profiles {

inline const ibm::blink::contract& native() {
    if (ibm::chrome::bridge{chrome_dom_extra::build}.matches()) {
        return chrome_dom_extra::native;
    }
    return chrome_dom_data::native;
}
}
