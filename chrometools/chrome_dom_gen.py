import argparse
from pathlib import Path
import re
import struct
import subprocess
import uuid


SYMBOLS = {
    "all_contents": "?GetAllWebContents@WebContentsImpl@content@@",
    "destroy_contents": "??R__destroy_vector@?$vector@V?$raw_ptr@VWebContentsImpl@content@@",
    "primary_frame": "?GetPrimaryMainFrame@WebContentsImpl@content@@UEAA",
    "committed_url": "?GetLastCommittedURL@RenderFrameHostImpl@content@@",
    "live_frame": "?IsRenderFrameLive@RenderFrameHostImpl@content@@",
    "execute": "?ExecuteJavaScript@RenderFrameHostImpl@content@@",
    "execute_isolated": "?ExecuteJavaScriptInIsolatedWorld@RenderFrameHostImpl@content@@",
    "ui_runner": "?GetUIThreadTaskRunner@content@@",
    "post_task": "?PostTask@TaskRunner@base@@",
    "destroy_runner": "?Destruct@TaskRunnerTraits@base@@",
}


NATIVE_SYMBOLS = {
    "main_thread": "?MainThread@Thread@blink@@",
    "main_runner": "?GetTaskRunner@MainThreadImpl@scheduler@blink@@",
    "each_frame": "?ForEach@RenderFrame@content@@",
    "web_frame": "?GetWebFrame@RenderFrameImpl@content@@UEAA",
    "document": "?GetDocument@WebLocalFrameImpl@blink@@",
    "reset_node": "?Reset@WebNode@blink@@",
    "unwrap_node": "??BWebNode@blink@@",
    "query": "?QuerySelector@WebNode@blink@@",
    "string_utf16": "??0WebString@blink@@QEAA@V?$basic_string_view@_S",
    "reset_string": "?Reset@WebString@blink@@",
    "text_content": "?TextContent@WebElement@blink@@",
    "set_text": "?setTextContent@Node@blink@@",
    "get_attribute": "?GetAttribute@WebElement@blink@@",
    "set_attribute": "?SetAttribute@WebElement@blink@@",
    "remove_node": "?remove@Node@blink@@QEAAXXZ",
    "insert_sheet": "?InsertStyleSheet@WebDocument@blink@@",
    "remove_sheet": "?RemoveInsertedStyleSheet@WebDocument@blink@@",
    "set_html": "?SetInnerHTMLWithoutTrustedTypes@Element@blink@@",
    "node_id": "?GetDomNodeId@WebNode@blink@@",
    "from_id": "?FromDomNodeId@WebNode@blink@@",
    "is_element": "?IsElementNode@WebNode@blink@@",
    "connected": "?IsConnected@WebNode@blink@@",
    "node_document": "?GetDocument@WebNode@blink@@",
    "node_construct": "??0WebNode@blink@@QEAA@PEAVNode@1@@Z",
    "parent": "?ParentNode@WebNode@blink@@",
    "parent_or_host": "?ParentOrShadowHostNode@WebNode@blink@@",
    "first_child": "?FirstChild@WebNode@blink@@",
    "next_sibling": "?NextSibling@WebNode@blink@@",
    "shadow": "?OpenOrClosedShadowRoot@WebElement@blink@@",
    "query_all": "?QuerySelectorAll@WebNode@blink@@",
    "delete_sized": "??3@YAXPEAX_K@Z",
    "computed_value": "?GetComputedValue@WebElement@blink@@",
    "bounds": "?BoundsInWidget@WebElement@blink@@",
    "atomic_string": "??0AtomicString@blink@@QEAA@AEBVString@1@@Z",
    "create_element": "?createElementNS@Document@blink@@QEAAPEAVElement@2@AEBVAtomicString@2@0AEAVExceptionState@2@@Z",
    "create_text": "?createTextNode@Document@blink@@",
    "unwrap_document": "??BWebDocument@blink@@",
    "append": "?AppendChild@ContainerNode@blink@@QEAAPEAVNode@2@PEAV32@AEAVExceptionState@2@@Z",
    "insert_before": "?InsertBefore@ContainerNode@blink@@QEAAPEAVNode@2@PEAV32@0AEAVExceptionState@2@@Z",
    "create_fragment": "?CreateFragmentFromMarkup@blink@@",
    "parse_fragment": "?ParseHTML@DocumentFragment@blink@@",
    "copy_string": "??0WebString@blink@@QEAA@AEBVString@1@@Z",
    "document_url": "?Url@WebDocument@blink@@",
    "node_text": "?textContent@Node@blink@@",
    "node_vtable": "??_7Node@blink@@6B@",
}

EXTRA_SYMBOLS = {
    "isolate": "?GetCurrent@Isolate@v8@@",
    "main_context": "?MainWorldScriptContext@WebLocalFrameImpl@blink@@",
    "enter_context": "?Enter@Context@v8@@",
    "exit_context": "?Exit@Context@v8@@",
    "scope_extensions": "?DeleteExtensions@HandleScope@v8@@",
    "try_construct": "??0TryCatch@v8@@QEAA@PEAVIsolate@1@@Z",
    "try_destroy": "??1TryCatch@v8@@QEAA@XZ",
    "has_caught": "?HasCaught@TryCatch@v8@@",
    "caught_exception": "?Exception@TryCatch@v8@@",
    "v8_string": "?NewFromTwoByte@String@v8@@",
    "v8_length": "?Length@String@v8@@",
    "v8_write": "?Write@String@v8@@QEBAX",
    "compile": "?Compile@Script@v8@@",
    "run": "?Run@Script@v8@@QEAA?AV?$MaybeLocal@VValue@v8@@@2@V?$Local@VContext@v8@@@2@@Z",
    "stringify": "?Stringify@JSON@v8@@",
    "to_string": "?ToString@Value@v8@@",
    "is_promise": "?IsPromise@Value@v8@@",
    "promise_state": "?State@Promise@v8@@",
    "promise_result": "?Result@Promise@v8@@",
    "globalize": "?GlobalizeReference@api_internal@v8@@",
    "dispose_global": "?DisposeGlobal@api_internal@v8@@",
    "checkpoint": "?PerformCheckpoint@MicrotasksScope@v8@@",
    "terminate": "?TerminateExecution@Isolate@v8@@",
    "cancel_terminate": "?CancelTerminateExecution@Isolate@v8@@",
    "execution_context": "?GetExecutionContext@Document@blink@@",
    "canvas_context": "?GetCanvasRenderingContext@HTMLCanvasElement@blink@@",
    "canvas_attrs_vtable": "??_7CanvasContextCreationAttributesCore@blink@@6B@",
    "fill_rect": "?fillRect@Canvas2DRecorderContext@blink@@",
    "clear_rect": "?clearRect@Canvas2DRecorderContext@blink@@",
    "begin_path": "?beginPath@Canvas2DRecorderContext@blink@@",
    "move_to": "?moveTo@CanvasPath@blink@@",
    "line_to": "?lineTo@CanvasPath@blink@@",
    "stroke": "?stroke@Canvas2DRecorderContext@blink@@QEAAXXZ",
    "line_width": "?setLineWidth@Canvas2DRecorderContext@blink@@",
    "fill_style": "?setFillStyle@Canvas2DRecorderContext@blink@@",
    "stroke_style": "?setStrokeStyle@Canvas2DRecorderContext@blink@@",
    "fill_text": "?fillText@BaseRenderingContext2D@blink@@QEAAXAEBVString@2@NN@Z",
    "html_tag": "?HasHTMLTagName@WebElement@blink@@",
    "frame_cached": "?IsInBackForwardCache@WebLocalFrameImpl@blink@@",
    "document_frame": "?GetFrame@Document@blink@@",
    "frame_window": "?DomWindow@LocalFrame@blink@@QEAAPEAV",
    "computed_style": "?getComputedStyle@LocalDOMWindow@blink@@",
    "computed_property": "?getPropertyValue@CSSComputedStyleDeclaration@blink@@",
}

INPUT_SYMBOLS = {
    "input_widget": "?LocalRootFrameWidget@WebLocalFrameImpl@blink@@",
    "input_sink": "?GetFrameSinkId@WebFrameWidgetImpl@blink@@UEAAAEBV",
    "input_view": "?ViewRect@WebFrameWidgetImpl@blink@@UEAA",
    "input_dips": "?BlinkSpaceToDIPs@WebFrameWidgetImpl@blink@@UEAA",
    "input_visible": "?VisibleBoundsInWidget@WebElement@blink@@",
    "input_now": "?Now@TimeTicks@base@@",
    "input_mouse_vtable": "??_7WebMouseEvent@blink@@6B@",
    "input_wheel_vtable": "??_7WebMouseWheelEvent@blink@@6B@",
    "input_host": "?FromID@RenderWidgetHostImpl@content@@SAPEAV12@HH@Z",
    "input_host_sink": "?GetFrameSinkId@RenderWidgetHostImpl@content@@UEAA",
    "input_mouse": "?ForwardMouseEvent@RenderWidgetHostImpl@content@@UEAA",
    "input_wheel": "?ForwardWheelEvent@RenderWidgetHostImpl@content@@UEAA",
    "input_key": "?ForwardKeyboardEvent@RenderWidgetHostImpl@content@@UEAA",
    "input_focus": "?Focus@RenderWidgetHostImpl@content@@UEAA",
    "input_ui_key": "??0KeyEvent@ui@@QEAA@W4EventType@1@W4KeyboardCode@1@W4DomCode@1@HVDomKey@1@VTimeTicks@base@@_N@Z",
    "input_ui_key_destroy": "??1KeyEvent@ui@@UEAA@XZ",
    "input_native_key": "??0NativeWebKeyboardEvent@input@@QEAA@AEBVKeyEvent@ui@@@Z",
    "input_native_key_destroy": "??1NativeWebKeyboardEvent@input@@UEAA@XZ",
    "input_dom_code": "?UsLayoutKeyboardCodeToDomCode@ui@@",
    "input_dom_key": "?DomCodeToUsLayoutDomKey@ui@@",
    "input_focused": "?FocusedElement@WebDocument@blink@@",
    "input_blink": "?DIPsToBlinkSpace@WebFrameWidgetImpl@blink@@UEAA?AVRectF",
    "input_hit": "?HitTestResultAt@WebFrameWidgetImpl@blink@@UEAA",
    "input_hit_element": "?GetElement@WebHitTestResult@blink@@",
    "input_hit_reset": "?Reset@WebHitTestResult@blink@@",
    "input_selection": "?HasSelection@WebLocalFrameImpl@blink@@",
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dll", type=Path)
    parser.add_argument("pdb", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--namespace", default="chrome_dom_data")
    parser.add_argument(
        "--verify-layout",
        action="store_true",
        help="also verify PDB type layouts (requires several GB of RAM)",
    )
    args = parser.parse_args()
    assert re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", args.namespace)
    data = args.dll.read_bytes()
    pe = struct.unpack_from("<I", data, 0x3c)[0]
    machine, count = struct.unpack_from("<HH", data, pe + 4)
    assert data[pe:pe + 4] == b"PE\0\0" and machine == 0x8664
    opt_size = struct.unpack_from("<H", data, pe + 20)[0]
    sections = [
        struct.unpack_from("<8sIIII", data, pe + 24 + opt_size + 40 * i)
        for i in range(count)
    ]

    def offset(rva):
        for _, size, address, raw_size, raw in sections:
            if address <= rva < address + min(size, raw_size):
                return raw + rva - address
        raise ValueError(f"unmapped RVA {rva:x}")

    image_size = struct.unpack_from("<I", data, pe + 24 + 56)[0]
    debug_rva, debug_size = struct.unpack_from("<II", data, pe + 24 + 112 + 6 * 8)
    cv = None
    for index in range(debug_size // 28):
        record = struct.unpack_from("<IIHHIIII", data, offset(debug_rva) + 28 * index)
        if record[4] == 2:
            cv = data[record[7]:record[7] + record[5]]
    assert cv and cv[:4] == b"RSDS"
    guid, age = cv[4:20], struct.unpack_from("<I", cv, 20)[0]

    build_guid = str(uuid.UUID(bytes_le=guid))
    reviewed_builds = {
        "9e2c53dc-c370-fe14-4c4c-44205044422e",
        "01132ce8-a5ea-37e9-4c4c-44205044422e",
    }
    assert build_guid in reviewed_builds, (
        "unreviewed Chrome ABI: review the native layouts before extending this generator"
    )
    summary = subprocess.check_output(["llvm-pdbutil", "dump", "-summary", str(args.pdb)], text=True)
    assert build_guid.lower() in summary.lower(), "PDB GUID does not match DLL"

    with args.pdb.open("rb") as pdb:
        header = pdb.read(56)
        assert header.startswith(b"Microsoft C/C++ MSF 7.00")
        block_size, _, _, directory_size, _, block_map = struct.unpack_from("<6I", header, 32)
        pdb.seek(block_map * block_size)
        block_count = (directory_size + block_size - 1) // block_size
        blocks = struct.unpack(f"<{block_count}I", pdb.read(4 * block_count))
        directory = bytearray()
        for block in blocks:
            pdb.seek(block * block_size)
            directory.extend(pdb.read(block_size))
        streams = struct.unpack_from("<I", directory)[0]
        sizes = struct.unpack_from(f"<{streams}I", directory, 4)
        preceding_blocks = sum(
            (size + block_size - 1) // block_size
            for size in sizes[:3]
            if size != 0xffffffff
        )
        start = 4 + streams * 4 + preceding_blocks * 4
        dbi_block = struct.unpack_from("<I", directory, start)[0]
        pdb.seek(dbi_block * block_size + 8)
        assert struct.unpack("<I", pdb.read(4))[0] == age, "PDB DBI age does not match DLL"
    if args.verify_layout:
        from chrome_abi import verify
        verify(args.pdb)
    symbols = {}
    native_symbols = dict(NATIVE_SYMBOLS)
    string_optional = build_guid == "01132ce8-a5ea-37e9-4c4c-44205044422e"
    if string_optional:
        native_symbols["string_utf16"] = "?FromUtf16@WebString@blink@@"
    wanted_symbols = (
        SYMBOLS | native_symbols | EXTRA_SYMBOLS | INPUT_SYMBOLS
        | {"document_active": "?IsActive@WebDocument@blink@@"}
    )
    process = subprocess.Popen(
        ["llvm-pdbutil", "dump", "-publics", str(args.pdb)],
        stdout=subprocess.PIPE,
        text=True,
    )
    wanted = None
    for line in process.stdout:
        match = re.search(r"`([^`]+)`", line)
        if match:
            wanted = next(
                (key for key, prefix in wanted_symbols.items() if match[1].startswith(prefix)),
                None,
            )
        elif wanted:
            match = re.search(r"addr = (\d+):(\d+)", line)
            if match:
                section, address = map(int, match.groups())
                rva = sections[section - 1][2] + address
                assert wanted not in symbols or symbols[wanted] == rva, f"ambiguous {wanted}"
                symbols[wanted] = rva
                wanted = None
    assert process.wait() == 0 and symbols.keys() == wanted_symbols.keys(), (
        f"missing symbols: {wanted_symbols.keys() - symbols.keys()}"
    )
    image_base = struct.unpack_from("<Q", data, pe + 24 + 24)[0]
    slots = struct.unpack_from("<128Q", data, offset(symbols["node_vtable"]))
    set_text_slot = slots.index(image_base + symbols["set_text"])
    guid_bytes = [f"0x{byte:02x}" for byte in guid]
    lines = [
        "#pragma once",
        "",
        "#include <ibm/blink.hpp>",
        "",
        f"namespace {args.namespace} {{",
        "inline constexpr ibm::chrome::contract build{",
        "    .guid = {" + ", ".join(guid_bytes[:14]) + ",",
        "        " + ", ".join(guid_bytes[14:]) + "},",
        f"    .age = {age},",
        f"    .image_size = 0x{image_size:x},",
    ]
    lines.extend(f"    .{name} = 0x{symbols[name]:x}," for name in SYMBOLS)
    lines.extend([
        "};",
        "",
        "inline constexpr ibm::blink::contract native{",
        "    .image = &build,",
    ])
    lines.extend(
        f"    .{name} = 0x{symbols[name]:x},"
        for name in NATIVE_SYMBOLS
        if name != "node_vtable"
    )
    lines.append(f"    .set_text_slot = {set_text_slot},")
    lines.extend(f"    .{name} = 0x{symbols[name]:x}," for name in EXTRA_SYMBOLS)
    lines.append(f"    .string_optional = {int(string_optional)},")
    lines.append(f"    .document_active = 0x{symbols['document_active']:x},")
    lines.extend(f"    .{name} = 0x{symbols[name]:x}," for name in INPUT_SYMBOLS)
    lines.extend(["};", "}", ""])
    args.output.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    print(
        f"Resolved {len(symbols)} functions; GUID={build_guid}, "
        f"age={age}, image={image_size} bytes"
    )


if __name__ == "__main__":
    main()
