#include <ibm/session.hpp>

namespace {
using namespace ibm::dom;
const wchar_t* operation_names[] = {L"documents", L"query", L"text", L"attribute", L"set-text",
    L"set-attribute", L"set-html", L"append-html", L"remove", L"create", L"create-text", L"move",
    L"parent", L"first-child", L"next-sibling", L"shadow", L"stylesheet", L"remove-stylesheet",
    L"shadow-stylesheet", L"remove-shadow-stylesheet", L"computed", L"bounds", L"canvas", L"script",
    L"watch", L"unwatch", L"stop", L"mouse-move", L"click", L"type", L"key", L"scroll", L"drag"};

bool integer(const wchar_t* text, uint32_t& value) {
    value = 0;
    if (!*text) {
        return false;
    }
    while (*text) {
        if (*text < L'0' || *text > L'9' || value > (MAXDWORD - (*text - L'0')) / 10) {
            return false;
        }
        value = value * 10 + *text++ - L'0';
    }
    return true;
}

bool parse_operation(const wchar_t* text, operation& out) {
    for (uint32_t i = 0; i < sizeof(operation_names) / sizeof(*operation_names); ++i) {
        if (!lstrcmpW(text, operation_names[i])) {
            out = static_cast<operation>(i);
            return true;
        }
    }
    if (!lstrcmpW(text, L"list")) {
        out = operation::documents;
        return true;
    }
    return false;
}

double decimal(const wchar_t* text) {
    bool negative = *text == L'-';
    if (negative) {
        ++text;
    }
    double value = 0;
    double scale = 1;
    while (*text >= L'0' && *text <= L'9') {
        value = value * 10 + *text++ - L'0';
    }
    if (*text == L'.') {
        ++text;
        while (*text >= L'0' && *text <= L'9') {
            scale *= 10;
            value += (*text++ - L'0') / scale;
        }
    }
    return negative ? -value : value;
}

char output_buffer[256 * 1024];
size_t output_size = 0;

void put(char c) {
    if (output_size < sizeof(output_buffer)) {
        output_buffer[output_size++] = c;
    }
}

void put(const char* text) {
    while (*text) {
        put(*text++);
    }
}

void number(int64_t value) {
    if (value < 0) {
        put('-');
        value = -value;
    }
    char digits[24];
    size_t i = 0;
    do {
        digits[i++] = static_cast<char>('0' + value % 10);
        value /= 10;
    } while (value);
    while (i) {
        put(digits[--i]);
    }
}

void string(const char16_t* text) {
    put('"');
    while (*text) {
        unsigned c = *text++;
        if (c == u'"' || c == u'\\') {
            put('\\');
            put(static_cast<char>(c));
        } else if (c >= 32 && c < 127) {
            put(static_cast<char>(c));
        } else {
            put("\\u");
            for (int shift = 12; shift >= 0; shift -= 4) {
                put("0123456789abcdef"[(c >> shift) & 15]);
            }
        }
    }
    put('"');
}

int usage() {
    const char text[] =
        "usage: domctl <browser-pid> list|stop|unwatch <rule>\n       domctl <browser-pid> watch "
        "<rule> "
        "<operation> <url-glob> <selector> <name> <data>\n       domctl <browser-pid> "
        "<renderer-pid> "
        "<document-id> <operation> <selector> [name] [data] [flags] [node] [other] [n0..n7]\n";
    DWORD value;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), text, sizeof(text) - 1, &value, nullptr);
    return 2;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) {
        return usage();
    }
    uint32_t browser_pid = 0;
    if (!integer(argv[1], browser_pid) || !browser_pid) {
        return usage();
    }
    packet request{};
    if (parse_operation(argv[2], request.op)) {
        if (request.op == operation::watch) {
            operation action{};
            if (argc != 9 || !integer(argv[3], request.rule) || !parse_operation(argv[4], action)) {
                return usage();
            }
            request.flags = static_cast<uint32_t>(action);
            if (!copy(request.url, reinterpret_cast<char16_t*>(argv[5])) ||
                !copy(request.selector, reinterpret_cast<char16_t*>(argv[6])) ||
                !copy(request.name, reinterpret_cast<char16_t*>(argv[7])) ||
                !copy(request.data, reinterpret_cast<char16_t*>(argv[8]))) {
                return usage();
            }
        } else if (request.op == operation::unwatch) {
            if (argc != 4 || !integer(argv[3], request.rule)) {
                return usage();
            }
        } else if ((request.op != operation::documents && request.op != operation::stop) ||
            argc != 3) {
            return usage();
        }
    } else {
        uint32_t document = 0;
        if (argc < 6 || !integer(argv[2], request.pid) || !integer(argv[3], document) ||
            !parse_operation(argv[4], request.op)) {
            return usage();
        }
        request.document = static_cast<int32_t>(document);
        if (!copy(request.selector, reinterpret_cast<char16_t*>(argv[5]))) {
            return usage();
        }
        if (argc > 6 && !copy(request.name, reinterpret_cast<char16_t*>(argv[6]))) {
            return usage();
        }
        if (argc > 7 && !copy(request.data, reinterpret_cast<char16_t*>(argv[7]))) {
            return usage();
        }
        if (argc > 8 && !integer(argv[8], request.flags)) {
            return usage();
        }
        uint32_t value = 0;
        if (argc > 9) {
            if (!integer(argv[9], value)) {
                return usage();
            }
            request.node = static_cast<int32_t>(value);
        }
        if (argc > 10) {
            if (!integer(argv[10], value)) {
                return usage();
            }
            request.other = static_cast<int32_t>(value);
        }
        for (int i = 11; i < argc && i < 19; ++i) {
            request.numbers[i - 11] = decimal(argv[i]);
        }
    }
    const DWORD status = client{browser_pid}.send(request);
    request.status = status;
    put("{\"status\":");
    number(status);
    put(",\"kind\":");
    number(request.kind);
    put(",\"length\":");
    number(request.length);
    put(",\"node\":");
    number(request.node);
    put(",\"data\":");
    string(request.data);
    put(",\"numbers\":[");
    for (int i = 0; i < 4; ++i) {
        if (i) {
            put(',');
        }
        number(static_cast<int64_t>(request.numbers[i]));
    }
    put("],\"nodes\":[");
    if (request.op == operation::query) {
        for (uint32_t i = 0; i < request.count && i < 512; ++i) {
            if (i) {
                put(',');
            }
            number(request.nodes[i]);
        }
    }
    put("],\"documents\":[");
    if (request.op == operation::documents) {
        for (uint32_t i = 0; i < request.count && i < 64; ++i) {
            if (i) {
                put(',');
            }
            put("{\"pid\":");
            number(request.documents[i].pid);
            put(",\"id\":");
            number(request.documents[i].id);
            put(",\"url\":");
            string(request.documents[i].url);
            put('}');
        }
    }
    put("]}\n");
    DWORD written;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), output_buffer, static_cast<DWORD>(output_size),
        &written, nullptr);
    return status ? 1 : 0;
}
