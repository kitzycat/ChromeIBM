#pragma once

#include "chrome.hpp"

namespace ibm::input {
class adapter;
}

namespace ibm::blink {

struct contract {
    const chrome::contract* image;
    uint32_t main_thread;
    uint32_t main_runner;
    uint32_t each_frame;
    uint32_t web_frame;
    uint32_t document;
    uint32_t reset_node;
    uint32_t unwrap_node;
    uint32_t query;
    uint32_t string_utf16;
    uint32_t reset_string;
    uint32_t text_content;
    uint32_t set_text;
    uint32_t get_attribute;
    uint32_t set_attribute;
    uint32_t remove_node;
    uint32_t insert_sheet;
    uint32_t remove_sheet;
    uint32_t set_html;
    uint32_t node_id;
    uint32_t from_id;
    uint32_t is_element;
    uint32_t connected;
    uint32_t node_document;
    uint32_t node_construct;
    uint32_t parent;
    uint32_t parent_or_host;
    uint32_t first_child;
    uint32_t next_sibling;
    uint32_t shadow;
    uint32_t query_all;
    uint32_t delete_sized;
    uint32_t computed_value;
    uint32_t bounds;
    uint32_t atomic_string;
    uint32_t create_element;
    uint32_t create_text;
    uint32_t unwrap_document;
    uint32_t append, insert_before, create_fragment, parse_fragment, copy_string, document_url,
        node_text;
    uint32_t set_text_slot;
    uint32_t isolate;
    uint32_t main_context;
    uint32_t enter_context;
    uint32_t exit_context;
    uint32_t scope_extensions;
    uint32_t try_construct;
    uint32_t try_destroy;
    uint32_t has_caught;
    uint32_t caught_exception;
    uint32_t v8_string;
    uint32_t v8_length;
    uint32_t v8_write;
    uint32_t compile;
    uint32_t run;
    uint32_t stringify;
    uint32_t to_string;
    uint32_t is_promise;
    uint32_t promise_state;
    uint32_t promise_result;
    uint32_t globalize;
    uint32_t dispose_global;
    uint32_t checkpoint;
    uint32_t terminate;
    uint32_t cancel_terminate;
    uint32_t execution_context;
    uint32_t canvas_context;
    uint32_t canvas_attrs_vtable;
    uint32_t fill_rect;
    uint32_t clear_rect;
    uint32_t begin_path;
    uint32_t move_to;
    uint32_t line_to;
    uint32_t stroke;
    uint32_t line_width;
    uint32_t fill_style;
    uint32_t stroke_style;
    uint32_t fill_text;
    uint32_t html_tag;
    uint32_t frame_cached;
    uint32_t document_frame;
    uint32_t frame_window;
    uint32_t computed_style;
    uint32_t computed_property;
    uint32_t string_optional;
    uint32_t document_active;
    uint32_t input_widget;
    uint32_t input_sink;
    uint32_t input_view;
    uint32_t input_dips;
    uint32_t input_visible;
    uint32_t input_now;
    uint32_t input_mouse_vtable;
    uint32_t input_wheel_vtable;
    uint32_t input_host;
    uint32_t input_host_sink;
    uint32_t input_mouse;
    uint32_t input_wheel;
    uint32_t input_key;
    uint32_t input_focus;
    uint32_t input_ui_key;
    uint32_t input_ui_key_destroy;
    uint32_t input_native_key;
    uint32_t input_native_key_destroy;
    uint32_t input_dom_code;
    uint32_t input_dom_key;
    uint32_t input_focused;
    uint32_t input_blink;
    uint32_t input_hit;
    uint32_t input_hit_element;
    uint32_t input_hit_reset;
    uint32_t input_selection;
};

class renderer;
class element;
class document;
class canvas;
class script_engine;

namespace detail {

struct alignas(8) node_storage {
    uint8_t bytes[40]{};
};

struct string_view {
    const char16_t* data;
    size_t size;
};

struct exception_state {
    uintptr_t context[3]{};
    void* isolate = nullptr;
    bool had_exception = false;
    bool swallow = false;
    uint8_t padding[6]{};
};

static_assert(sizeof(exception_state) == 40);
}

class text {
public:
    text(const text&) = delete;
    text& operator=(const text&) = delete;

    text(text&& other) noexcept : engine_(other.engine_), impl_(other.impl_) {
        other.impl_ = nullptr;
    }

    ~text();

    [[nodiscard]] bool is_null() const {
        return !impl_;
    }

    [[nodiscard]] size_t size() const {
        return impl_ ? reinterpret_cast<const uint32_t*>(impl_)[1] : 0;
    }

    [[nodiscard]] char16_t operator[](size_t index) const {
        if (index >= size()) {
            return 0;
        }
        const auto* bytes = static_cast<const uint8_t*>(impl_);
        const auto flags =
            __atomic_load_n(reinterpret_cast<const uint32_t*>(bytes + 8), __ATOMIC_RELAXED);
        return flags & 1 ? bytes[12 + index] : reinterpret_cast<const char16_t*>(bytes + 12)[index];
    }

    size_t copy_to(char16_t* output, size_t capacity) const {
        const size_t length = size();
        if (output && capacity) {
            size_t i = 0;
            while (i < length && i + 1 < capacity) {
                output[i] = (*this)[i];
                ++i;
            }
            output[i] = 0;
        }
        return length;
    }

    [[nodiscard]] bool equals(const char16_t* value) const {
        size_t i = 0;
        while (value[i]) {
            if (i >= size() || (*this)[i] != value[i]) {
                return false;
            }
            ++i;
        }
        return i == size();
    }

private:
    friend class element;
    friend class document;
    friend class canvas;
    friend class script_engine;
    friend class ::ibm::input::adapter;
    text(const renderer& engine, const char16_t* value);

    explicit text(const renderer& engine) : engine_(&engine) {}

    const renderer* engine_;
    void* impl_ = nullptr;
};

class renderer {
public:
    explicit renderer(const contract& build) : build_(build), module_(mem::module("chrome.dll")) {}

    [[nodiscard]] bool matches() const {
        return chrome::bridge{*build_.image}.matches();
    }

    DWORD on_main(DWORD (*function)(void*), void* argument) const {
        if (!matches()) {
            return ERROR_REVISION_MISMATCH;
        }
        constexpr wchar_t flag[] = L"--type=renderer";
        bool correct_role = false;
        for (const wchar_t* cursor = GetCommandLineW(); *cursor; ++cursor) {
            size_t i = 0;
            while (flag[i] && cursor[i] == flag[i]) {
                ++i;
            }
            if (!flag[i] && (!cursor[i] || cursor[i] == L' ' || cursor[i] == L'"')) {
                correct_role = true;
                break;
            }
        }
        if (!correct_role) {
            return ERROR_NOT_SUPPORTED;
        }
        void* thread = at<void* (*)()>(build_.main_thread)();
        if (!thread) {
            return ERROR_INVALID_STATE;
        }
        void* runner = nullptr;
        at<void (*)(void*, void**, uint8_t)>(build_.main_runner)(thread, &runner, 0);
        return chrome::detail::dispatch(runner, module_.base + build_.image->post_task,
            module_.base + build_.image->destroy_runner, function, argument);
    }

    void for_each(bool (*visit)(document&, void*), void* argument) const;

private:
    friend class text;
    friend class element;
    friend class document;
    friend class canvas;
    friend class script_engine;
    friend class ::ibm::input::adapter;

    template <class T>
    T at(uint32_t rva) const {
        return reinterpret_cast<T>(module_.base + rva);
    }

    const contract& build_;
    mem::module_info module_;
};

inline text::text(const renderer& engine, const char16_t* value) : engine_(&engine) {
    size_t length = 0;
    while (value[length]) {
        ++length;
    }
    const detail::string_view view{value, length};
    if (engine.build_.string_optional) {
        struct optional_view {
            detail::string_view value;
            bool present;
            uint8_t padding[7];
        };

        const optional_view input{view, true, {}};
        engine.at<void (*)(void**, const void*)>(engine.build_.string_utf16)(&impl_, &input);
    } else {
        engine.at<void (*)(void**, const detail::string_view*)>(engine.build_.string_utf16)(
            &impl_, &view);
    }
}

inline text::~text() {
    engine_->at<void (*)(void**)>(engine_->build_.reset_string)(&impl_);
}

class element {
public:
    element(const element&) = delete;
    element& operator=(const element&) = delete;
    element(element&&) = delete;

    ~element() {
        engine_->at<void (*)(void*)>(engine_->build_.reset_node)(&node_);
    }

    [[nodiscard]] explicit operator bool() const {
        return raw() != nullptr;
    }

    [[nodiscard]] int id() const {
        return *this ? engine_->at<int (*)(const void*)>(engine_->build_.node_id)(&node_) : 0;
    }

    [[nodiscard]] bool is_element() const {
        return *this && engine_->at<bool (*)(const void*)>(engine_->build_.is_element)(&node_);
    }

    [[nodiscard]] bool connected() const {
        return *this && engine_->at<bool (*)(const void*)>(engine_->build_.connected)(&node_);
    }

    [[nodiscard]] int document_id() const {
        if (!*this) {
            return 0;
        }
        detail::node_storage value;
        engine_->at<void (*)(const void*, void*)>(engine_->build_.node_document)(&node_, &value);
        const int result = engine_->at<int (*)(const void*)>(engine_->build_.node_id)(&value);
        engine_->at<void (*)(void*)>(engine_->build_.reset_node)(&value);
        return result;
    }

    [[nodiscard]] element parent() const {
        return element{*engine_, engine_->build_.parent, node_};
    }

    [[nodiscard]] element parent_or_host() const {
        return element{*engine_, engine_->build_.parent_or_host, node_};
    }

    [[nodiscard]] element first_child() const {
        return element{*engine_, engine_->build_.first_child, node_};
    }

    [[nodiscard]] element next_sibling() const {
        return element{*engine_, engine_->build_.next_sibling, node_};
    }

    [[nodiscard]] element shadow() const {
        return element{*engine_, is_element() ? engine_->build_.shadow : 0, node_};
    }

    struct rectangle {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
    };

    [[nodiscard]] rectangle bounds() const {
        rectangle value;
        if (is_element()) {
            engine_->at<void (*)(const void*, rectangle*)>(engine_->build_.bounds)(&node_, &value);
        }
        return value;
    }

    [[nodiscard]] text computed(const char16_t* property) const {
        text result{*engine_};
        if (is_element()) {
            detail::node_storage owner;
            engine_->at<void (*)(const void*, void*)>(engine_->build_.node_document)(
                &node_, &owner);
            void* doc =
                engine_->at<void* (*)(const void*)>(engine_->build_.unwrap_document)(&owner);
            void* frame = engine_->at<void* (*)(const void*)>(engine_->build_.document_frame)(doc);
            if (frame) {
                void* window = engine_->at<void* (*)(void*)>(engine_->build_.frame_window)(frame);
                text empty{*engine_, u""}, name{*engine_, property};
                void* declaration = engine_->at<void* (*)(const void*, void*, const void*)>(
                    engine_->build_.computed_style)(window, raw(), &empty.impl_);
                if (declaration) {
                    engine_->at<void (*)(void*, void**, const void*)>(
                        engine_->build_.computed_property)(declaration, &result.impl_, &name.impl_);
                }
            }
            engine_->at<void (*)(void*)>(engine_->build_.reset_node)(&owner);
        }
        return result;
    }

    size_t query_all(const char16_t* selector, bool (*visit)(element&, void*), void* argument,
        bool pierce = false, unsigned depth = 0) const {
        if (!*this) {
            return 0;
        }
        text input{*engine_, selector};
        chrome::detail::vector values{};
        engine_->at<void (*)(const void*, void*, const void*)>(engine_->build_.query_all)(
            &node_, &values, &input.impl_);
        size_t visited = 0;
        auto* nodes = reinterpret_cast<detail::node_storage*>(values.data);
        bool proceed = true;
        for (size_t i = 0; i < values.size; ++i) {
            element value{*engine_, raw_tag{},
                engine_->at<void* (*)(const void*)>(engine_->build_.unwrap_node)(nodes + i)};
            ++visited;
            if (!visit(value, argument)) {
                proceed = false;
                break;
            }
        }
        for (size_t i = 0; i < values.size; ++i) {
            engine_->at<void (*)(void*)>(engine_->build_.reset_node)(nodes + i);
        }
        if (values.data) {
            engine_->at<void (*)(void*, size_t)>(engine_->build_.delete_sized)(
                values.data, values.capacity * sizeof(*nodes));
        }
        if (pierce && proceed && depth < 64) {
            shadow_search search{selector, visit, argument, 0, true, depth};

            query_all(u"*", visit_shadow_host, &search);
            visited += search.count;
        }
        return visited;
    }

    [[nodiscard]] element query_deep(const char16_t* selector) const {
        int found = 0;
        query_all(selector, remember_node, &found, true);
        return element{*engine_, found, document_id()};
    }

    [[nodiscard]] element query(const char16_t* selector) const {
        return element{*engine_, node_, selector};
    }

    [[nodiscard]] text content() const {
        text result{*engine_};
        if (*this) {
            engine_->at<void (*)(void*, void**, bool, void*, unsigned)>(engine_->build_.node_text)(
                raw(), &result.impl_, false, nullptr, ~0u);
        }
        return result;
    }

    bool set_text(const char16_t* value) {
        void* target = raw();
        if (!target) {
            return false;
        }
        text input{*engine_, value};
        auto* function = (*static_cast<void***>(target))[engine_->build_.set_text_slot];
        reinterpret_cast<void (*)(void*, const void*)>(function)(target, &input.impl_);
        return true;
    }

    bool set_html(const char16_t* markup) {
        if (!is_element()) {
            return false;
        }
        void* target = raw();
        if (!target) {
            return false;
        }
        text input{*engine_, markup};
        detail::exception_state error;
        engine_->at<void (*)(void*, const void*, void*)>(engine_->build_.set_html)(
            target, &input.impl_, &error);
        return !error.had_exception;
    }

    [[nodiscard]] text attribute(const char16_t* name) const {
        text result{*engine_};
        if (is_element()) {
            text key{*engine_, name};
            engine_->at<void (*)(const void*, void**, const void*)>(engine_->build_.get_attribute)(
                &node_, &result.impl_, &key.impl_);
        }
        return result;
    }

    bool set_attribute(const char16_t* name, const char16_t* value) {
        if (!is_element()) {
            return false;
        }
        text key{*engine_, name}, input{*engine_, value};
        engine_->at<void (*)(void*, const void*, const void*)>(engine_->build_.set_attribute)(
            &node_, &key.impl_, &input.impl_);

        text actual{*engine_};
        engine_->at<void (*)(const void*, void**, const void*)>(engine_->build_.get_attribute)(
            &node_, &actual.impl_, &key.impl_);
        return !actual.is_null() && actual.equals(value);
    }

    bool remove() {
        void* target = raw();
        if (!target) {
            return false;
        }
        engine_->at<void (*)(void*)>(engine_->build_.remove_node)(target);
        return true;
    }

    bool append(element& child) {
        return insert_before(child, nullptr);
    }

    bool insert_before(element& child, const element* before) {
        if (!container() || !child || engine_ != child.engine_ ||
            (before && before->engine_ != engine_)) {
            return false;
        }
        detail::exception_state error;
        engine_->at<void* (*)(void*, void*, void*, void*)>(engine_->build_.insert_before)(
            raw(), child.raw(), before ? before->raw() : nullptr, &error);
        return !error.had_exception;
    }

    bool prepend(element& child) {
        auto before = first_child();
        return insert_before(child, before ? &before : nullptr);
    }

    bool append_html(const char16_t* markup, bool prepend = false) {
        if (!is_element()) {
            return false;
        }
        detail::node_storage owner;
        engine_->at<void (*)(const void*, void*)>(engine_->build_.node_document)(&node_, &owner);
        void* doc = engine_->at<void* (*)(const void*)>(engine_->build_.unwrap_document)(&owner);
        text empty{*engine_, u""}, input{*engine_, markup};
        void* fragment = engine_->at<void* (*)(void*, const void*, const void*, int)>(
            engine_->build_.create_fragment)(doc, &empty.impl_, &empty.impl_, 1);
        element rooted{*engine_, raw_tag{}, fragment};
        engine_->at<void (*)(void*, const void*, void*, void*, int, void*)>(
            engine_->build_.parse_fragment)(fragment, &input.impl_, raw(), nullptr, 1, nullptr);
        engine_->at<void (*)(void*)>(engine_->build_.reset_node)(&owner);
        return prepend ? this->prepend(rooted) : append(rooted);
    }

private:
    static bool remember_node(element& value, void* data) {
        *static_cast<int*>(data) = value.id();
        return false;
    }

    struct shadow_search {
        const char16_t* selector;
        bool (*visit)(element&, void*);
        void* argument;
        size_t count = 0;
        bool proceed = true;
        unsigned depth;
    };

    static bool visit_shadow_node(element& node, void* data) {
        auto& item = *static_cast<shadow_search*>(data);
        item.proceed = item.visit(node, item.argument);
        return item.proceed;
    }

    static bool visit_shadow_host(element& host, void* data) {
        auto& value = *static_cast<shadow_search*>(data);
        auto shadow = host.shadow();
        if (shadow) {
            value.count +=
                shadow.query_all(value.selector, visit_shadow_node, &value, true, value.depth + 1);
        }
        return value.proceed;
    }

    friend class document;
    friend class canvas;
    friend class script_engine;
    friend class ::ibm::input::adapter;

    struct raw_tag {};

    element(const renderer& engine, raw_tag, void* raw) : engine_(&engine) {
        engine.at<void (*)(void*, void*)>(engine.build_.node_construct)(&node_, raw);
    }

    element(const renderer& engine, uint32_t getter, const detail::node_storage& from)
        : engine_(&engine) {
        if (getter && engine.at<void* (*)(const void*)>(engine.build_.unwrap_node)(&from)) {
            engine.at<void (*)(const void*, void*)>(getter)(&from, &node_);
        }
    }

    element(const renderer& engine, int id, int owner) : engine_(&engine) {
        engine.at<void (*)(void*, int)>(engine.build_.from_id)(&node_, id);
        if (*this && (document_id() != owner || !connected())) {
            engine.at<void (*)(void*)>(engine.build_.reset_node)(&node_);
        }
    }

    bool container() const {
        auto* value = static_cast<const uint8_t*>(raw());
        return value && (value[24] & 16);
    }

    element(const renderer& engine, const detail::node_storage& parent, const char16_t* selector)
        : engine_(&engine) {
        text input{engine, selector};

        if (engine.at<void* (*)(const void*)>(engine.build_.unwrap_node)(&parent)) {
            engine.at<void (*)(const void*, void*, const void*)>(engine.build_.query)(
                &parent, &node_, &input.impl_);
        }
    }

    void* raw() const {
        return engine_->at<void* (*)(const void*)>(engine_->build_.unwrap_node)(&node_);
    }

    const renderer* engine_;
    detail::node_storage node_;
};

enum class css_origin : int {
    author,
    user
};

class document {
public:
    document(const document&) = delete;
    document& operator=(const document&) = delete;

    ~document() {
        engine_->at<void (*)(void*)>(engine_->build_.reset_node)(&node_);
    }

    [[nodiscard]] explicit operator bool() const {
        return engine_->at<void* (*)(const void*)>(engine_->build_.unwrap_node)(&node_) != nullptr;
    }

    [[nodiscard]] int id() const {
        return *this ? engine_->at<int (*)(const void*)>(engine_->build_.node_id)(&node_) : 0;
    }

    [[nodiscard]] element resolve(int node_id) const {
        return element{*engine_, node_id, id()};
    }

    [[nodiscard]] bool active() const {
        return *this && engine_->at<bool (*)(const void*)>(engine_->build_.document_active)(&node_);
    }

    [[nodiscard]] element root() const {
        return element{*engine_, element::raw_tag{},
            engine_->at<void* (*)(const void*)>(engine_->build_.unwrap_node)(&node_)};
    }

    [[nodiscard]] element create(
        const char16_t* tag, const char16_t* name_space = u"http://www.w3.org/1999/xhtml") const {
        text tag_source{*engine_, tag}, ns_source{*engine_, name_space}, name{*engine_},
            ns{*engine_};
        engine_->at<void (*)(void**, const void*)>(engine_->build_.atomic_string)(
            &name.impl_, &tag_source.impl_);
        engine_->at<void (*)(void**, const void*)>(engine_->build_.atomic_string)(
            &ns.impl_, &ns_source.impl_);
        detail::exception_state error;
        void* raw_doc =
            engine_->at<void* (*)(const void*)>(engine_->build_.unwrap_document)(&node_);
        void* raw = engine_->at<void* (*)(void*, const void*, const void*, void*)>(
            engine_->build_.create_element)(raw_doc, &ns.impl_, &name.impl_, &error);
        return element{*engine_, element::raw_tag{}, error.had_exception ? nullptr : raw};
    }

    [[nodiscard]] element create_text(const char16_t* value) const {
        text input{*engine_, value};
        void* raw_doc =
            engine_->at<void* (*)(const void*)>(engine_->build_.unwrap_document)(&node_);
        void* raw = engine_->at<void* (*)(void*, const void*)>(engine_->build_.create_text)(
            raw_doc, &input.impl_);
        return element{*engine_, element::raw_tag{}, raw};
    }

    [[nodiscard]] text url() const {
        alignas(8) uint8_t storage[128]{};
        engine_->at<void (*)(const void*, void*)>(engine_->build_.document_url)(&node_, storage);
        text result{*engine_};
        engine_->at<void (*)(void**, const void*)>(engine_->build_.copy_string)(
            &result.impl_, storage);
        engine_->at<void (*)(void*)>(engine_->build_.reset_string)(storage);
        return result;
    }

    [[nodiscard]] element query(const char16_t* selector) const {
        return element{*engine_, node_, selector};
    }

    bool set_stylesheet(
        const char16_t* key, const char16_t* source, css_origin origin = css_origin::author) {
        if (!*this || !*key) {
            return false;
        }
        text name{*engine_, key}, css{*engine_, source}, returned_key{*engine_};
        engine_->at<void (*)(void*, const void*, int)>(engine_->build_.remove_sheet)(
            &node_, &name.impl_, static_cast<int>(origin));
        engine_->at<void (*)(void*, void**, const void*, const void*, int, int)>(
            engine_->build_.insert_sheet)(
            &node_, &returned_key.impl_, &css.impl_, &name.impl_, static_cast<int>(origin), 0);
        return true;
    }

    bool remove_stylesheet(const char16_t* key, css_origin origin = css_origin::author) {
        if (!*this || !*key) {
            return false;
        }
        text name{*engine_, key};
        engine_->at<void (*)(void*, const void*, int)>(engine_->build_.remove_sheet)(
            &node_, &name.impl_, static_cast<int>(origin));
        return true;
    }

    bool set_shadow_stylesheet(element& host, const char16_t* key, const char16_t* source) const {
        if (!*key || host.document_id() != id()) {
            return false;
        }
        auto scope = host.shadow();
        if (!scope) {
            return false;
        }

        stylesheet_search found{key};

        scope.query_all(u"style", find_shadow_sheet, &found);
        if (found.id) {
            auto existing = resolve(found.id);
            return existing.content().equals(source) || existing.set_text(source);
        }
        auto sheet = create(u"style");
        return sheet && sheet.set_attribute(u"data-ibm-sheet", key) && sheet.set_text(source) &&
            scope.append(sheet);
    }

    bool remove_shadow_stylesheet(element& host, const char16_t* key) const {
        auto scope = host.shadow();
        if (!scope || host.document_id() != id()) {
            return false;
        }

        stylesheet_search found{key};

        scope.query_all(u"style", remove_shadow_sheet, &found);
        return true;
    }

private:
    struct stylesheet_search {
        const char16_t* key;
        int id = 0;
    };

    static bool find_shadow_sheet(element& value, void* data) {
        auto& item = *static_cast<stylesheet_search*>(data);
        if (value.attribute(u"data-ibm-sheet").equals(item.key)) {
            item.id = value.id();
            return false;
        }
        return true;
    }

    static bool remove_shadow_sheet(element& value, void* data) {
        if (value.attribute(u"data-ibm-sheet").equals(static_cast<stylesheet_search*>(data)->key)) {
            value.remove();
        }
        return true;
    }

    friend class renderer;
    friend class script_engine;
    friend class canvas;
    friend class ::ibm::input::adapter;

    document(const renderer& engine, void* frame) : engine_(&engine), frame_(frame) {
        engine.at<void (*)(void*, void*)>(engine.build_.document)(frame, &node_);
    }

    const renderer* engine_;
    detail::node_storage node_;
    void* frame_;
};

inline void renderer::for_each(bool (*visit)(document&, void*), void* argument) const {
    struct visitor {
        const renderer& engine;
        bool (*function)(document&, void*);
        void* argument;

        visitor(const renderer& value, bool (*fn)(document&, void*), void* context)
            : engine(value), function(fn), argument(context) {}

        virtual bool next(void* frame) {
            void* web = engine.at<void* (*)(void*)>(engine.build_.web_frame)(frame);
            if (!web) {
                return true;
            }
            if (engine.at<bool (*)(const void*)>(engine.build_.frame_cached)(web)) {
                return true;
            }
            document value{engine, web};
            return !value.active() || function(value, argument);
        }

        virtual ~visitor() = default;
    } adapter{*this, visit, argument};

    at<void (*)(void*)>(build_.each_frame)(&adapter);
}

}
