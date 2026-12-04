#include "../injector/mapper.hpp"
#include "chrome_profiles.hpp"
#include <ibm/canvas.hpp>
#include <ibm/input.hpp>
#include <ibm/module.hpp>
#include <ibm/session.hpp>
#include <tlhelp32.h>
#include <winternl.h>

namespace {
using namespace ibm::dom;
constexpr size_t max_agents = 64;
constexpr size_t max_rules = 16;

struct handles {
    HANDLE mapping = nullptr, request = nullptr, response = nullptr, parent = nullptr,
           stop = nullptr;
};

struct agent {
    DWORD pid = 0;
    DWORD error = 0;
    HANDLE process = nullptr;
    handles ipc;
    packet* shared = nullptr;
    bool attached = false;
    ULONGLONG attempted = 0;
};

struct rule {
    bool active = false;
    uint32_t next = 0;
    packet command;
};

ibm::module::context* bootstrap;
HANDLE source_file = nullptr;
HANDLE ready = nullptr;
DWORD startup = ERROR_IO_PENDING;
handles channel;
packet* shared = nullptr;
agent agents[max_agents];

struct rule_store {
    rule* data = nullptr;

    rule* begin() {
        return data;
    }

    rule* end() {
        return data + max_rules;
    }

    rule& operator[](size_t i) {
        return data[i];
    }
} rules;

ibm::blink::renderer engine{chrome_profiles::native()};
ibm::input::pointer input_pointer;

bool valid(const packet& message) {
    return message.version == protocol_version && message.timeout_ms > 0 &&
        message.timeout_ms <= 60000 && message.selector[511] == 0 && message.name[127] == 0 &&
        message.data[8191] == 0 && message.url[511] == 0;
}

bool glob(const char16_t* pattern, const ibm::blink::text& text) {
    size_t message = 0;
    size_t t = 0;
    size_t star = ~size_t{};
    size_t retry = 0;
    if (!*pattern) {
        return true;
    }
    while (t < text.size()) {
        if (pattern[message] == u'?' || pattern[message] == text[t]) {
            ++message;
            ++t;
        } else if (pattern[message] == u'*') {
            star = message++;
            retry = t;
        } else if (star != ~size_t{}) {
            message = star + 1;
            t = ++retry;
        } else {
            return false;
        }
    }
    while (pattern[message] == u'*') {
        ++message;
    }
    return !pattern[message];
}

bool collect_node(ibm::blink::element& node, void* data) {
    auto& message = *static_cast<packet*>(data);
    if (message.count == 512) {
        message.status = ERROR_MORE_DATA;
        return false;
    }
    message.nodes[message.count++] = node.id();
    return true;
}

void apply(ibm::blink::document& page, packet& message, bool policy = false) {
    using ibm::blink::element;
    auto root = page.root();
    if (message.op == operation::input_target) {
        ibm::input::target targets[2];
        static_assert(sizeof(targets) <= sizeof(message.nodes));
        const bool coordinates = (message.flags & input_coordinates) != 0;
        auto source = message.node ? page.resolve(message.node) : root.query_deep(message.selector);
        if (!coordinates && !source) {
            message.status = ERROR_NOT_FOUND;
            return;
        }
        if (message.kind == 2) {
            if (!source) {
                message.status = ERROR_NOT_FOUND;
                return;
            }
            message.status = ibm::input::adapter::resolve(page, nullptr, targets[0]);
            if (message.status) {
                return;
            }
            targets[0].html_drag = ibm::input::adapter::requires_desktop_drag(source);
            __builtin_memcpy(message.nodes, targets, sizeof(targets));
            return;
        }
        const bool for_drag = message.rule == static_cast<uint32_t>(operation::drag);
        message.status = ibm::input::adapter::resolve(
            page, coordinates ? nullptr : &source, targets[0], for_drag);
        if (message.status) {
            return;
        }
        if (coordinates) {
            const size_t coordinate =
                message.rule == static_cast<uint32_t>(operation::scroll) ? 2 : 0;
            targets[0].bounds = {static_cast<float>(message.numbers[coordinate]),
                static_cast<float>(message.numbers[coordinate + 1]), 1, 1};
        }
        message.node = source ? source.id() : 0;
        if (message.kind == 1) {
            message.status = ibm::input::adapter::probe(page,
                static_cast<float>(message.numbers[4]), static_cast<float>(message.numbers[5]),
                coordinates ? 0 : message.node, for_drag, targets[0].html_drag);
            if (message.status) {
                return;
            }
        }
        if (message.rule == static_cast<uint32_t>(operation::drag)) {
            if (coordinates) {
                targets[1] = targets[0];
                targets[1].bounds = {static_cast<float>(message.numbers[2]),
                    static_cast<float>(message.numbers[3]), 1, 1};
            } else {
                auto destination =
                    message.other ? page.resolve(message.other) : root.query_deep(message.name);
                message.status = ibm::input::adapter::resolve(page, &destination, targets[1]);
                if (message.status) {
                    return;
                }
            }
        }
        __builtin_memcpy(message.nodes, targets, sizeof(targets));
        return;
    }
    if (message.op == operation::query) {
        auto parent = message.node ? page.resolve(message.node) : page.root();
        if (!parent) {
            message.status = ERROR_NOT_FOUND;
            return;
        }
        parent.query_all(message.selector, collect_node, &message, (message.flags & 1) != 0);
        return;
    }
    if (message.op == operation::stylesheet || message.op == operation::remove_stylesheet) {
        const auto origin =
            message.flags & 2 ? ibm::blink::css_origin::user : ibm::blink::css_origin::author;
        bool ok = message.op == operation::stylesheet
            ? page.set_stylesheet(message.name, message.data, origin)
            : page.remove_stylesheet(message.name, origin);
        message.status = ok ? 0 : ERROR_INVALID_DATA;
        return;
    }
    auto node = message.node ? page.resolve(message.node) : root.query_deep(message.selector);
    if (!node) {
        message.status = ERROR_NOT_FOUND;
        return;
    }
    bool ok = true;
    switch (message.op) {
        case operation::text:
            message.length = static_cast<uint32_t>(node.content().copy_to(message.data, 8192));
            break;
        case operation::attribute:
            message.length =
                static_cast<uint32_t>(node.attribute(message.name).copy_to(message.data, 8192));
            break;
        case operation::computed:
            message.length =
                static_cast<uint32_t>(node.computed(message.name).copy_to(message.data, 8192));
            break;
        case operation::set_text:
            if (!policy || !node.content().equals(message.data)) {
                ok = node.set_text(message.data);
            }
            break;
        case operation::set_attribute:
            if (!policy || !node.attribute(message.name).equals(message.data)) {
                ok = node.set_attribute(message.name, message.data);
            }
            break;
        case operation::set_html:
            ok = node.set_html(message.data);
            break;
        case operation::append_html:
            ok = node.append_html(message.data, (message.flags & 1) != 0);
            break;
        case operation::remove:
            ok = node.remove();
            break;
        case operation::create: {
            auto made = page.create(
                message.name, *message.url ? message.url : u"http://www.w3.org/1999/xhtml");
            ok = made && node.append(made);
            if (ok) {
                message.node = made.id();
            }
            break;
        }
        case operation::create_text: {
            auto made = page.create_text(message.data);
            ok = node.append(made);
            if (ok) {
                message.node = made.id();
            }
            break;
        }
        case operation::move: {
            auto parent = page.resolve(message.other);
            ok = parent && ((message.flags & 1) ? parent.prepend(node) : parent.append(node));
            break;
        }
        case operation::parent:
            message.node = node.parent_or_host().id();
            break;
        case operation::first_child:
            message.node = node.first_child().id();
            break;
        case operation::next_sibling:
            message.node = node.next_sibling().id();
            break;
        case operation::shadow:
            message.node = node.shadow().id();
            break;
        case operation::bounds: {
            auto bounds = node.bounds();
            message.numbers[0] = bounds.x;
            message.numbers[1] = bounds.y;
            message.numbers[2] = bounds.width;
            message.numbers[3] = bounds.height;
            break;
        }
        case operation::shadow_stylesheet:
            ok = page.set_shadow_stylesheet(node, message.name, message.data);
            break;
        case operation::remove_shadow_stylesheet:
            ok = page.remove_shadow_stylesheet(node, message.name);
            break;
        case operation::canvas: {
            ibm::blink::canvas canvas{page, node};
            if (!canvas) {
                ok = false;
                break;
            }
            switch (static_cast<drawing>(message.flags)) {
                case drawing::fill_rect:
                    canvas.fill_rect(message.numbers[0], message.numbers[1], message.numbers[2],
                        message.numbers[3]);
                    break;
                case drawing::clear:
                    canvas.clear(message.numbers[0], message.numbers[1], message.numbers[2],
                        message.numbers[3]);
                    break;
                case drawing::begin_path:
                    canvas.begin_path();
                    break;
                case drawing::move_to:
                    canvas.move_to(message.numbers[0], message.numbers[1]);
                    break;
                case drawing::line_to:
                    canvas.line_to(message.numbers[0], message.numbers[1]);
                    break;
                case drawing::stroke:
                    canvas.stroke();
                    break;
                case drawing::line_width:
                    canvas.line_width(message.numbers[0]);
                    break;
                case drawing::fill_style:
                    ok = canvas.fill_style(message.data);
                    break;
                case drawing::stroke_style:
                    ok = canvas.stroke_style(message.data);
                    break;
                case drawing::fill_text:
                    canvas.fill_text(message.data, message.numbers[0], message.numbers[1]);
                    break;
                default:
                    ok = false;
            }
            break;
        }
        default:
            message.status = ERROR_NOT_SUPPORTED;
            return;
    }
    if (!ok) {
        message.status = ERROR_INVALID_DATA;
    } else if (message.length >= 8192) {
        message.status = ERROR_INSUFFICIENT_BUFFER;
    } else {
        message.status = 0;
    }
}

bool execute_document(ibm::blink::document& page, void* data) {
    auto& message = *static_cast<packet*>(data);
    if (message.op == operation::documents) {
        if (message.count == 64) {
            message.status = ERROR_MORE_DATA;
            return false;
        }
        auto& out = message.documents[message.count++];
        out.pid = GetCurrentProcessId();
        out.id = page.id();
        page.url().copy_to(out.url, 512);
        message.status = 0;
        return true;
    }
    if (page.id() != message.document) {
        return true;
    }
    message.status = 0;
    apply(page, message);
    return false;
}

DWORD execute(void* data) {
    auto& message = *static_cast<packet*>(data);
    message.status = message.op == operation::documents ? 0 : ERROR_NOT_FOUND;
    message.count = 0;
    message.length = 0;
    engine.for_each(execute_document, &message);
    return 0;
}

void set_rule(packet& message) {
    if (message.rule == 0 || message.rule > max_rules) {
        message.status = ERROR_INVALID_PARAMETER;
        return;
    }
    auto& watch_rule = rules[message.rule - 1];
    if (message.op == operation::unwatch) {
        watch_rule.active = false;
        message.status = 0;
        return;
    }
    const auto op = static_cast<operation>(message.flags);
    if (op != operation::stylesheet && op != operation::shadow_stylesheet &&
        op != operation::set_text && op != operation::set_attribute) {
        message.status = ERROR_NOT_SUPPORTED;
        return;
    }
    watch_rule.command = message;
    watch_rule.command.op = op;
    watch_rule.command.flags = 0;
    watch_rule.command.node = 0;
    watch_rule.command.count = 0;
    watch_rule.command.length = 0;
    watch_rule.command.status = 0;
    watch_rule.next = 0;
    watch_rule.active = true;
    message.status = 0;
}

struct watch_context {
    ibm::blink::document* page;
    packet* message;
};

bool maintain_node(ibm::blink::element& node, void* data) {
    auto& context = *static_cast<watch_context*>(data);
    context.message->node = node.id();
    apply(*context.page, *context.message, true);
    context.message->node = 0;
    return true;
}

bool maintain_document(ibm::blink::document& page, void*) {
    for (auto& watch_rule : rules) {
        if (watch_rule.active && glob(watch_rule.command.url, page.url())) {
            if (watch_rule.command.op == operation::stylesheet) {
                const int id = page.id();
                bool installed = false;
                for (uint32_t i = 0; i < watch_rule.command.count; ++i) {
                    if (watch_rule.command.nodes[i] == id) {
                        installed = true;
                    }
                }
                if (!installed) {
                    apply(page, watch_rule.command, true);
                    if (!watch_rule.command.status) {
                        if (watch_rule.command.count < 512) {
                            watch_rule.command.nodes[watch_rule.command.count++] = id;
                        } else {
                            watch_rule.command.nodes[watch_rule.next++ % 512] = id;
                        }
                    }
                }
            } else {
                watch_context context{&page, &watch_rule.command};
                page.root().query_all(watch_rule.command.selector, maintain_node, &context, true);
            }
        }
    }
    return true;
}

DWORD maintain(void*) {
    engine.for_each(maintain_document, nullptr);
    return 0;
}

DWORD WINAPI renderer_loop(void*) {
    shared = static_cast<packet*>(
        MapViewOfFile(channel.mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(packet)));
    startup = shared ? 0 : GetLastError();
    SetEvent(ready);
    if (!shared) {
        return startup;
    }
    HANDLE waiters[] = {channel.parent, channel.stop, channel.request};
    bool stopped = false;
    while (!stopped) {
        const DWORD wait = WaitForMultipleObjects(3, waiters, FALSE, 100);
        if (wait == WAIT_OBJECT_0 || wait == WAIT_OBJECT_0 + 1 || wait == WAIT_FAILED) {
            break;
        }
        if (wait == WAIT_OBJECT_0 + 2) {
            auto& message = *shared;
            if (!valid(message)) {
                message.status = ERROR_INVALID_DATA;
            } else if (message.op == operation::stop) {
                message.status = 0;
                stopped = true;
            } else if (message.op == operation::watch || message.op == operation::unwatch) {
                set_rule(message);
            } else if (message.op == operation::script) {
                char16_t code[8192];
                for (size_t i = 0; i < 8192; ++i) {
                    code[i] = message.data[i];
                }
                auto out = ibm::blink::script_engine::evaluate(
                    engine, message.document, code, message.data, 8192, message.timeout_ms);
                message.status = out.status;
                message.kind = static_cast<uint32_t>(out.kind);
                message.length = static_cast<uint32_t>(out.length);
            } else {
                const auto status = engine.on_main(execute, &message);
                if (status) {
                    message.status = status;
                }
            }
            SetEvent(channel.response);
        }
        if (!stopped) {
            engine.on_main(maintain, nullptr);
        }
    }
    UnmapViewOfFile(shared);
    CloseHandle(channel.mapping);
    CloseHandle(channel.request);
    CloseHandle(channel.response);
    CloseHandle(channel.parent);
    CloseHandle(channel.stop);
    HeapFree(GetProcessHeap(), 0, rules.data);
    CloseHandle(source_file);
    return 0;
}

void release(agent& connection) {
    if (connection.shared) {
        UnmapViewOfFile(connection.shared);
    }
    if (connection.ipc.mapping) {
        CloseHandle(connection.ipc.mapping);
    }
    if (connection.ipc.request) {
        CloseHandle(connection.ipc.request);
    }
    if (connection.ipc.response) {
        CloseHandle(connection.ipc.response);
    }
    if (connection.ipc.stop) {
        CloseHandle(connection.ipc.stop);
    }
    if (connection.process) {
        CloseHandle(connection.process);
    }
    connection = {};
}

bool send(agent& connection, packet& message) {
    if (!connection.attached) {
        message.status = connection.error;
        return false;
    }
    *connection.shared = message;
    ResetEvent(connection.ipc.response);
    SetEvent(connection.ipc.request);
    HANDLE waiters[] = {connection.process, connection.ipc.response};

    const DWORD wait = WaitForMultipleObjects(2, waiters, FALSE, message.timeout_ms + 5000);
    if (wait != WAIT_OBJECT_0 + 1) {
        connection.attached = false;
        SetEvent(connection.ipc.stop);
        connection.error = wait == WAIT_TIMEOUT ? ERROR_TIMEOUT : ERROR_PROCESS_ABORTED;
        message.status = connection.error;
        return false;
    }
    message = *connection.shared;
    return true;
}

bool input_operation(operation op) {
    return op >= operation::mouse_move && op <= operation::drag;
}

DWORD prepare_input(
    agent& connection, const packet& command, ibm::input::target (&targets)[2], int& node) {
    packet request = command;
    request.op = operation::input_target;
    request.rule = static_cast<uint32_t>(command.op);
    if (!send(connection, request) || request.status) {
        return request.status;
    }
    __builtin_memcpy(targets, request.nodes, sizeof(targets));
    node = request.node;
    return 0;
}

int virtual_key(const char16_t* name) {
    struct key_name {
        const char16_t* name;
        int code;
    };

    const key_name special[] = {{u"Enter", 13}, {u"Tab", 9}, {u"Backspace", 8}, {u"Delete", 46},
        {u"Escape", 27}, {u"ArrowLeft", 37}, {u"ArrowUp", 38}, {u"ArrowRight", 39},
        {u"ArrowDown", 40}, {u"Home", 36}, {u"End", 35}, {u"PageUp", 33}, {u"PageDown", 34},
        {u"Space", 32}, {u"Shift", 16}, {u"Control", 17}, {u"Alt", 18}, {u"Meta", 91}};
    for (const auto& item : special) {
        size_t i = 0;
        while (item.name[i] && item.name[i] == name[i]) {
            ++i;
        }
        if (!item.name[i] && !name[i]) {
            return item.code;
        }
    }
    if (name[0] && !name[1]) {
        if (name[0] >= u'a' && name[0] <= u'z') {
            return name[0] - u'a' + 'A';
        }
        if ((name[0] >= u'A' && name[0] <= u'Z') || (name[0] >= u'0' && name[0] <= u'9')) {
            return name[0];
        }
    }
    return 0;
}

int character_key(uint32_t character, int& modifiers) {
    if (character >= 'a' && character <= 'z') {
        return static_cast<int>(character - 'a' + 'A');
    }
    if (character >= 'A' && character <= 'Z') {
        modifiers |= 1;
        return static_cast<int>(character);
    }
    if (character >= '0' && character <= '9') {
        return static_cast<int>(character);
    }
    if (character == '\n' || character == '\r') {
        return 13;
    }
    if (character == '\t') {
        return 9;
    }
    if (character == ' ') {
        return 32;
    }
    const char plain[] = ";=,-./`[\\]'", shifted[] = ":+<_>?~{|}\"";
    const int codes[] = {186, 187, 188, 189, 190, 191, 192, 219, 220, 221, 222};
    for (size_t i = 0; plain[i]; ++i) {
        if (character == static_cast<unsigned char>(plain[i])) {
            return codes[i];
        }
        if (character == static_cast<unsigned char>(shifted[i])) {
            modifiers |= 1;
            return codes[i];
        }
    }
    const char symbols[] = ")!@#$%^&*(";
    for (int i = 0; i < 10; ++i) {
        if (character == static_cast<unsigned char>(symbols[i])) {
            modifiers |= 1;
            return '0' + i;
        }
    }
    return VK_PACKET;
}

DWORD stroke(const ibm::input::dispatcher& dispatch, const ibm::input::target& target, int key,
    int modifiers, uint32_t character, ULONGLONG deadline) {
    if (GetTickCount64() >= deadline) {
        return ERROR_TIMEOUT;
    }
    int key_modifier = 0;
    switch (key) {
        case 16:
            key_modifier = 1;
            break;
        case 17:
            key_modifier = 2;
            break;
        case 18:
            key_modifier = 4;
            break;
        case 91:
            key_modifier = 8;
            break;
    }
    const int keys[] = {16, 17, 18, 91};
    int held = 0;
    DWORD status = 0;
    for (int bit = 0; bit < 4; ++bit) {
        if ((modifiers & ~key_modifier) & (1 << bit)) {
            held |= 1 << bit;
            status = dispatch.key(target, keys[bit], held);
            if (status) {
                break;
            }
            Sleep(8 + input_pointer.random(16));
        }
    }
    if (!status) {
        status = dispatch.key(target, key, modifiers | key_modifier, false, false, character);
    }
    if (!status && character && !(modifiers & 14)) {
        status =
            dispatch.key(target, key, modifiers, false, true, character == '\n' ? '\r' : character);
    }
    Sleep(35 + input_pointer.random(40));
    const DWORD released =
        dispatch.key(target, key, modifiers & ~key_modifier, true, false, character);
    if (!status) {
        status = released;
    }
    for (int bit = 3; bit >= 0; --bit) {
        if (held & (1 << bit)) {
            held &= ~(1 << bit);
            const DWORD modifier_release = dispatch.key(target, keys[bit], held, true);
            if (!status) {
                status = modifier_release;
            }
        }
    }
    if (!status && GetTickCount64() >= deadline) {
        status = ERROR_TIMEOUT;
    }
    return status;
}

struct guard {
    agent* connection;
    packet* message;
};

DWORD validate_drag(void* message) {
    auto& validation = *static_cast<guard*>(message);
    ibm::input::target current[2];
    int node = 0;
    const auto status = prepare_input(*validation.connection, *validation.message, current, node);
    if (status) {
        return status;
    }
    return current[0].html_drag ? ERROR_NOT_SUPPORTED : 0;
}

DWORD perform_input(agent& connection, packet& command) {
    const uint32_t valid_flags = 15u | (3u << 8) | input_double_click | input_coordinates;
    if (command.flags & ~valid_flags || ((command.flags >> 8) & 3) > 2) {
        return ERROR_INVALID_PARAMETER;
    }
    if (command.op == operation::key && !virtual_key(command.name)) {
        return ERROR_INVALID_PARAMETER;
    }
    if ((command.flags & input_double_click) && command.op != operation::click) {
        return ERROR_INVALID_PARAMETER;
    }
    if ((command.flags & (3u << 8)) && command.op != operation::click &&
        command.op != operation::drag) {
        return ERROR_INVALID_PARAMETER;
    }
    if (command.op == operation::type_text) {
        for (size_t i = 0; command.data[i]; ++i) {
            const uint32_t canvas = command.data[i];
            if (canvas >= 0xd800 && canvas <= 0xdbff) {
                const uint32_t low = command.data[++i];
                if (low < 0xdc00 || low > 0xdfff) {
                    return ERROR_INVALID_DATA;
                }
            } else if (canvas >= 0xdc00 && canvas <= 0xdfff) {
                return ERROR_INVALID_DATA;
            }
        }
    }
    for (double number : command.numbers) {
        if (!__builtin_isfinite(number) || number < -100000 || number > 100000) {
            return ERROR_INVALID_PARAMETER;
        }
    }
    const ULONGLONG deadline = GetTickCount64() + command.timeout_ms;
    ibm::input::target targets[2];
    int node = 0;
    DWORD status = prepare_input(connection, command, targets, node);
    if (status) {
        return status;
    }
    if (command.op == operation::drag && targets[0].html_drag) {
        return ERROR_NOT_SUPPORTED;
    }
    if (command.flags & input_coordinates) {
        const auto& bounds = targets[0].bounds;
        if (bounds.x < 0 || bounds.y < 0 || bounds.x >= targets[0].view_width ||
            bounds.y >= targets[0].view_height) {
            return ERROR_INVALID_PARAMETER;
        }
    }
    const ibm::input::dispatcher dispatch{chrome_profiles::native()};
    status = dispatch.focus(targets[0]);
    if (status) {
        return status;
    }
    float x;
    float y;
    input_pointer.point(targets[0], x, y);
    if (command.flags & input_coordinates) {
        x = targets[0].bounds.x;
        y = targets[0].bounds.y;
    }
    const int modifiers = command.flags & 15;
    const int button = (command.flags >> 8) & 3;
    const int button_modifier = 1 << (6 + button);
    const bool already_focused =
        targets[0].focused && (command.op == operation::type_text || command.op == operation::key);
    if (!already_focused) {
        status = input_pointer.move(dispatch, targets[0], x, y, modifiers, -1, deadline);
        if (status) {
            return status;
        }
    }
    packet check = command;
    check.node = node;
    check.kind = 1;
    check.numbers[4] = x;
    check.numbers[5] = y;
    ibm::input::target refreshed[2];
    int checked_node = 0;
    status = prepare_input(connection, check, refreshed, checked_node);
    if (status) {
        return status;
    }

    if (x < refreshed[0].bounds.x || x >= refreshed[0].bounds.x + refreshed[0].bounds.width ||
        y < refreshed[0].bounds.y || y >= refreshed[0].bounds.y + refreshed[0].bounds.height) {
        return ERROR_RETRY;
    }
    targets[0] = refreshed[0];
    targets[1] = refreshed[1];
    if (command.op == operation::drag && targets[0].html_drag) {
        return ERROR_NOT_SUPPORTED;
    }
    if (command.op == operation::mouse_move) {
        return 0;
    }
    if (command.op == operation::scroll) {
        const float dx = static_cast<float>(command.numbers[0]),
                    dy = static_cast<float>(command.numbers[1]);
        const float weights[] = {1, 2, 3, 2, 1};
        for (float weight : weights) {
            if (GetTickCount64() >= deadline) {
                return ERROR_TIMEOUT;
            }
            status = dispatch.wheel(targets[0], x, y, dx * weight / 9, dy * weight / 9, modifiers);
            if (status) {
                return status;
            }
            Sleep(35 + input_pointer.random(45));
        }
        return 0;
    }
    const int clicks = command.flags & input_double_click ? 2 : 1;
    for (int click = 1; !already_focused && click <= clicks; ++click) {
        if (GetTickCount64() >= deadline) {
            return ERROR_TIMEOUT;
        }
        status = dispatch.mouse(targets[0], 0, x, y, modifiers | button_modifier, button, click);
        if (status) {
            return status;
        }
        Sleep(45 + input_pointer.random(55));
        if (command.op == operation::drag) {
            if (targets[1].sink.client != targets[0].sink.client ||
                targets[1].sink.routing != targets[0].sink.routing) {
                status = ERROR_NOT_SUPPORTED;
            } else {
                float end_x;
                float end_y;
                input_pointer.point(targets[1], end_x, end_y);
                if (command.flags & input_coordinates) {
                    end_x = targets[1].bounds.x;
                    end_y = targets[1].bounds.y;
                }
                packet dragging = check;
                dragging.kind = 2;

                guard guard_state{&connection, &dragging};

                status = input_pointer.move(dispatch, targets[0], end_x, end_y,
                    modifiers | button_modifier, button, deadline, nullptr, 0, validate_drag,
                    &guard_state);
                input_pointer.position(targets[0], x, y);
            }
        }
        const DWORD released = dispatch.mouse(targets[0], 1, x, y, modifiers, button, click);
        if (!status) {
            status = released;
        }
        if (status) {
            return status;
        }
        if (click < clicks) {
            Sleep(65 + input_pointer.random(65));
        }
    }
    if (command.op == operation::click || command.op == operation::drag) {
        return 0;
    }
    if (command.op == operation::key) {
        const int key = virtual_key(command.name);
        if (!key) {
            return ERROR_INVALID_PARAMETER;
        }
        uint32_t character = 0;
        if (key == 13 || key == 32 || (key >= '0' && key <= '9')) {
            character = static_cast<uint32_t>(key);
        } else if (key >= 'A' && key <= 'Z') {
            character = static_cast<uint32_t>((modifiers & 1) ? key : key + 32);
        }
        return stroke(dispatch, targets[0], key, modifiers, character, deadline);
    }
    for (size_t i = 0; command.data[i]; ++i) {
        status = prepare_input(connection, check, refreshed, checked_node);
        if (status) {
            return status;
        }
        if (!(command.flags & input_coordinates) && !refreshed[0].focused) {
            return ERROR_INVALID_STATE;
        }
        uint32_t character = command.data[i];
        if (character >= 0xd800 && character <= 0xdbff) {
            const uint32_t low = command.data[++i];
            if (low < 0xdc00 || low > 0xdfff) {
                return ERROR_INVALID_DATA;
            }
            character = 0x10000 + ((character - 0xd800) << 10) + (low - 0xdc00);
        } else if (character >= 0xdc00 && character <= 0xdfff) {
            return ERROR_INVALID_DATA;
        }
        int shifted = modifiers;
        const int key = character_key(character, shifted);
        status = stroke(dispatch, targets[0], key, shifted, character, deadline);
        if (status) {
            return status;
        }
        Sleep(15 + input_pointer.random(40));
    }
    return 0;
}

DWORD attach(agent& connection, DWORD pid) {
    connection.pid = pid;
    connection.attempted = GetTickCount64();
    connection.process =
        OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION |
                PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_DUP_HANDLE | SYNCHRONIZE,
            FALSE, pid);
    if (!connection.process) {
        return GetLastError();
    }
    connection.ipc.mapping = CreateFileMappingW(
        INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(packet), nullptr);
    connection.ipc.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    connection.ipc.response = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    connection.ipc.stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    connection.shared = static_cast<packet*>(MapViewOfFile(
        connection.ipc.mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(packet)));
    if (!connection.shared || !connection.ipc.request || !connection.ipc.response ||
        !connection.ipc.stop) {
        return GetLastError();
    }
    handles remote{};
    HANDLE locals[] = {connection.ipc.mapping, connection.ipc.request, connection.ipc.response,
        GetCurrentProcess(), connection.ipc.stop};
    HANDLE* targets[] = {
        &remote.mapping, &remote.request, &remote.response, &remote.parent, &remote.stop};
    size_t duplicated = 0;
    for (; duplicated < 5; ++duplicated) {
        if (!DuplicateHandle(GetCurrentProcess(), locals[duplicated], connection.process,
                targets[duplicated], duplicated == 3 ? SYNCHRONIZE : 0, FALSE,
                duplicated == 3 ? 0 : DUPLICATE_SAME_ACCESS)) {
            break;
        }
    }
    bool resident = false;
    const DWORD status = duplicated == 5
        ? ibm::map_module(connection.process, source_file, &remote, sizeof(remote), resident)
        : GetLastError();
    if (status || !resident) {
        HANDLE borrowed[] = {
            remote.mapping, remote.request, remote.response, remote.parent, remote.stop};
        for (auto h : borrowed) {
            if (!h) {
                continue;
            }
            HANDLE local = nullptr;
            if (DuplicateHandle(connection.process, h, GetCurrentProcess(), &local, 0, FALSE,
                    DUPLICATE_CLOSE_SOURCE | DUPLICATE_SAME_ACCESS)) {
                CloseHandle(local);
            }
        }
        return status ? status : ERROR_DLL_INIT_FAILED;
    }
    connection.attached = true;
    for (auto& rule : rules) {
        if (rule.active) {
            auto message = rule.command;
            message.flags = static_cast<uint32_t>(message.op);
            message.op = operation::watch;
            send(connection, message);
        }
    }
    return 0;
}

bool renderer_process(DWORD pid, const wchar_t* expected) {
    HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!process) {
        return false;
    }
    wchar_t path[32768];
    DWORD count = 32768;
    bool correct =
        QueryFullProcessImageNameW(process, 0, path, &count) && !lstrcmpiW(path, expected);
    using query_fn = LONG(NTAPI*)(HANDLE, ULONG, void*, ULONG, ULONG*);
    auto query = reinterpret_cast<query_fn>(
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess"));
    PROCESS_BASIC_INFORMATION basic{};
    PEB peb{};
    RTL_USER_PROCESS_PARAMETERS parameters{};
    if (!correct || !query || query(process, 0, &basic, sizeof(basic), nullptr) < 0 ||
        !ReadProcessMemory(process, basic.PebBaseAddress, &peb, sizeof(peb), nullptr) ||
        !ReadProcessMemory(
            process, peb.ProcessParameters, &parameters, sizeof(parameters), nullptr) ||
        parameters.CommandLine.Length >= sizeof(path) - 2 ||
        !ReadProcessMemory(
            process, parameters.CommandLine.Buffer, path, parameters.CommandLine.Length, nullptr)) {
        correct = false;
    } else {
        path[parameters.CommandLine.Length / 2] = 0;
        correct = false;
        const wchar_t flag[] = L"--type=renderer";
        for (auto* cursor = path; *cursor; ++cursor) {
            size_t i = 0;
            while (flag[i] && cursor[i] == flag[i]) {
                ++i;
            }
            if (!flag[i] && (!cursor[i] || cursor[i] == L' ' || cursor[i] == L'"')) {
                correct = true;
                break;
            }
        }
    }
    CloseHandle(process);
    return correct;
}

void discover() {
    for (auto& connection : agents) {
        if (connection.pid) {
            if (connection.process && WaitForSingleObject(connection.process, 0) == WAIT_OBJECT_0) {
                release(connection);
            } else if (!connection.attached && connection.error != ERROR_TIMEOUT &&
                GetTickCount64() - connection.attempted >= 1000) {
                release(connection);
            }
        }
    }
    wchar_t own[32768];
    DWORD length = 32768;
    if (!QueryFullProcessImageNameW(GetCurrentProcess(), 0, own, &length)) {
        return;
    }
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return;
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL ok = Process32FirstW(snapshot, &entry); ok; ok = Process32NextW(snapshot, &entry)) {
        if (entry.th32ParentProcessID != GetCurrentProcessId()) {
            continue;
        }
        bool known = false;
        agent* slot = nullptr;
        for (auto& connection : agents) {
            if (connection.pid == entry.th32ProcessID) {
                known = true;
            }
            if (!connection.pid && !slot) {
                slot = &connection;
            }
        }
        if (!known && slot && renderer_process(entry.th32ProcessID, own)) {
            slot->error = attach(*slot, entry.th32ProcessID);
        }
    }
    CloseHandle(snapshot);
}

void route(packet& message) {
    message.count = 0;
    message.status = 0;
    if (!valid(message)) {
        message.status = ERROR_INVALID_DATA;
        return;
    }
    if (input_operation(message.op)) {
        for (auto& connection : agents) {
            if (connection.pid == message.pid) {
                message.status = perform_input(connection, message);
                return;
            }
        }
        message.status = ERROR_NOT_FOUND;
        return;
    }
    if (message.op == operation::input_target) {
        message.status = ERROR_NOT_SUPPORTED;
        return;
    }
    if (message.op == operation::watch || message.op == operation::unwatch) {
        set_rule(message);
        if (message.status) {
            return;
        }
        for (auto& connection : agents) {
            if (connection.attached) {
                auto request = message;
                if (!send(connection, request) || request.status) {
                    message.status = request.status;
                }
            }
        }
        return;
    }
    if (message.op == operation::documents) {
        for (auto& connection : agents) {
            if (connection.pid) {
                if (!connection.attached) {
                    message.status = connection.error;
                    continue;
                }
                packet reply{};
                if (!send(connection, reply) || reply.status) {
                    message.status = reply.status;
                    continue;
                }
                for (uint32_t i = 0; i < reply.count; ++i) {
                    if (message.count == 64) {
                        message.status = ERROR_MORE_DATA;
                        return;
                    }
                    message.documents[message.count++] = reply.documents[i];
                }
            }
        }
        return;
    }
    for (auto& connection : agents) {
        if (connection.pid == message.pid) {
            send(connection, message);
            return;
        }
    }
    message.status = ERROR_NOT_FOUND;
}

DWORD WINAPI browser_loop(void*) {
    wchar_t path[64];
    pipe_name(GetCurrentProcessId(), path);
    HANDLE pipe = CreateNamedPipeW(path, PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_NOWAIT | PIPE_REJECT_REMOTE_CLIENTS, 1,
        sizeof(packet) * 2, sizeof(packet) * 2, 0, nullptr);
    startup = pipe == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    SetEvent(ready);
    if (startup) {
        return startup;
    }
    ULONGLONG next_scan = 0;
    bool stopping = false;
    while (!stopping) {
        if (GetTickCount64() >= next_scan) {
            discover();
            next_scan = GetTickCount64() + 250;
        }
        const BOOL connected = ConnectNamedPipe(pipe, nullptr);
        const DWORD connection_error = connected ? 0 : GetLastError();
        if (connection_error == ERROR_NO_DATA || connection_error == ERROR_BROKEN_PIPE) {
            DisconnectNamedPipe(pipe);
        }
        if (connected || connection_error == ERROR_PIPE_CONNECTED) {
            packet message{};
            DWORD bytes = 0;
            if (ReadFile(pipe, &message, sizeof(message), &bytes, nullptr)) {
                if (bytes != sizeof(message)) {
                    message.status = ERROR_INVALID_DATA;
                } else if (message.op == operation::stop) {
                    message.status = 0;
                    stopping = true;
                } else {
                    route(message);
                }
                WriteFile(pipe, &message, sizeof(message), &bytes, nullptr);

            } else if (GetLastError() == ERROR_BROKEN_PIPE) {
                DisconnectNamedPipe(pipe);
            }
        }
        Sleep(10);
    }
    for (auto& connection : agents) {
        if (connection.ipc.stop) {
            SetEvent(connection.ipc.stop);
        }
    }

    FlushFileBuffers(pipe);
    DisconnectNamedPipe(pipe);
    CloseHandle(pipe);
    for (auto& connection : agents) {
        release(connection);
    }
    CloseHandle(source_file);
    HeapFree(GetProcessHeap(), 0, rules.data);
    return 0;
}

DWORD WINAPI worker(void*) {
    if (!engine.matches()) {
        return ERROR_REVISION_MISMATCH;
    }
    source_file = bootstrap->source_file;
    const bool child = bootstrap->argument != nullptr;
    if (child) {
        channel = *static_cast<handles*>(bootstrap->argument);
    } else {
        const wchar_t* command = GetCommandLineW();
        for (auto* cursor = command; *cursor; ++cursor) {
            if (cursor[0] == L'-' && cursor[1] == L'-' && cursor[2] == L't' && cursor[3] == L'y' &&
                cursor[4] == L'p' && cursor[5] == L'e' && cursor[6] == L'=') {
                return ERROR_NOT_SUPPORTED;
            }
        }
    }
    rules.data =
        static_cast<rule*>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(rule) * max_rules));
    if (!rules.data) {
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ready) {
        const auto error = GetLastError();
        HeapFree(GetProcessHeap(), 0, rules.data);
        return error;
    }
    HANDLE thread =
        CreateThread(nullptr, 0, child ? renderer_loop : browser_loop, nullptr, 0, nullptr);
    if (!thread) {
        const auto error = GetLastError();
        CloseHandle(ready);
        HeapFree(GetProcessHeap(), 0, rules.data);
        return error;
    }
    WaitForSingleObject(ready, INFINITE);
    CloseHandle(ready);
    if (startup) {
        WaitForSingleObject(thread, INFINITE);
        HeapFree(GetProcessHeap(), 0, rules.data);
    }
    CloseHandle(thread);
    if (!startup) {
        bootstrap->resident = true;
    }
    return startup;
}
}

BOOL APIENTRY DllMain(HMODULE, DWORD reason, LPVOID reserved) {
    if (reason != DLL_PROCESS_ATTACH) {
        return TRUE;
    }
    bootstrap = static_cast<ibm::module::context*>(reserved);
    return ibm::module::start(reserved, worker);
}
