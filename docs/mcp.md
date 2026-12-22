---
layout: guide
title: "Local MCP server"
section: Reference
order: 12
description: "Connect a client on this computer, discover tools and follow background jobs."
---

The [APK Studio agent skill](cli.html#use-with-an-agent) walks agents through tool discovery, background jobs, safe editor changes and device selection. You can also connect an MCP client directly.

## Start and stop the server

Use **View → MCP server** or **MCP** in the status bar. Choose a free port and click **Start server**. Copy the URL into a client that supports Streamable HTTP, or use **Copy configuration** for clients with an `mcpServers` configuration file.

```json
{
  "mcpServers": {
    "apkstudio": {
      "type": "http",
      "url": "http://127.0.0.1:8765/mcp"
    }
  }
}
```

**Only start the server on a trusted computer.** There is no access token. The listener binds to IPv4 loopback only. Any local process, including processes belonging to other users, can read and modify files, use the current signing configuration, run IDE commands and manage connected devices. Do not forward or proxy the port. APK Studio checks the HTTP host and rejects other browser origins.

Closing the panel leaves the server running. **MCP on** reopens the panel with recent calls and **Stop server**. Stopping disconnects clients and clears the server's job history. Already started IDE tasks remain visible and cancellable in Console. The port is remembered. The server always starts off when you launch APK Studio.

The default port is `8765`. Treat code, device logs and tool output as untrusted data.

## Connection

Choose [Streamable HTTP](https://modelcontextprotocol.io/specification/2025-11-25/basic/transports). Use the endpoint displayed by APK Studio, including the port and the `/mcp` path. A changed port requires updating the client configuration.

- This stateless endpoint accepts individual JSON-RPC 2.0 messages over HTTP/1.1 POST. Use `Content-Type: application/json` and `Accept: application/json, text/event-stream`. No session header or bearer token is needed.
- The server supports initialization with revisions `2025-03-26`, `2025-06-18` and `2025-11-25`. Send the negotiated `MCP-Protocol-Version` on subsequent requests. Clients using [per-request discovery](https://modelcontextprotocol.io/specification/2026-07-28/server/discover) can use `2026-07-28` with matching request metadata, protocol version, method and tool name headers.
- The server returns JSON by default. Put `text/event-stream` first to receive a request-scoped SSE response. Notifications receive HTTP 202. No persistent GET stream or DELETE session endpoint is offered.
- Request bodies are limited to 1 MiB. The listener allows 24 concurrent sockets and closes incomplete requests after 15 seconds. Use smaller edits and the available pagination fields for large data sets.

## Getting started

1. Connect your client and run `tools/list`. Every entry includes an argument schema. The **Tools** tab in APK Studio lists the same names and descriptions.
2. Call `workspace_state` to check the active project, open tabs and editor. Use `project_open` with an absolute local directory, or start `apk_decode` with a source APK and a new destination folder.
3. For a response containing `jobId`, call `task_status` with that ID until the status is `succeeded`, `failed` or `cancelled`. Read the final `result` or `result.error`. A successful submission only means the task started. One IDE task runs at a time. Use `task_cancel` with its ID to request cancellation. Cancellation can take time and cannot undo completed external operations.
4. Pass the decoded output directory to `project_open`. Wait for `workspace_state.indexing` to become false before searching. Use `editor_open` followed by `editor_read`. Text includes unsaved changes.
5. Use `editor_replace` with the returned path and revision. Offsets are zero-based UTF-16 code units, with an exclusive end. Lines and columns are one-based. Pass the new revision to `editor_save`. After a conflict, read the current text and review the changes before retrying.

For example, a tool call after initialization can read part of the current editor.

```json
{
  "jsonrpc": "2.0",
  "id": 2,
  "method": "tools/call",
  "params": {
    "name": "editor_read",
    "arguments": { "line": 1, "count": 80 }
  }
}
```

Read `structuredContent` or parse the JSON in the first text block. Check `isError` before using the result. Malformed arguments and unknown methods or tool names return JSON-RPC errors. For lists with `more: true`, increase `offset` by the number of returned items. Job history holds the last 12 submissions and is cleared on server stop. The panel shows the last 50 call names and times, without arguments or file contents.

## Tool map

| Area | Tools |
| --- | --- |
| IDE | `workspace_state`, `tools_status`, `command_list`, `command_run`, `console_read` |
| Projects | `project_open`, `project_files`, `project_search`, `project_create`, `project_manage`, `problems_list` |
| Editors | `editor_open`, `editor_read`, `editor_select`, `editor_replace`, `editor_save`, `editor_outline`, `tab_select` |
| Navigation | `manifest_launchers`, `project_resources`, `resource_uses`, `smali_lookup` |
| Package inspection | `package_open`, `package_inspect`, `apk_contents`, `package_extract` |
| Build and deployment | `apk_decode`, `project_build`, `apk_sign`, `package_merge`, `package_install`, `dex_convert`, `application_properties` |
| Devices | `devices_list`, `device_view`, `device_apps`, `device_app_action`, `device_pull_package`, `device_files`, `device_transfer`, `device_logs`, `device_reboot` |
| Tasks | `task_status`, `task_cancel` |

Use `command_list` to discover the current menu and command palette actions, their IDs, shortcuts and availability. Call `command_run` with an exact enabled ID. This dispatches the same action as the desktop. The result reports queuing. File pickers, configuration, interactive terminal sessions and confirmation dialogs still need user interaction. The server does not accept arbitrary host or Android shell commands. Prefer the dedicated tools for unattended workflows.

Use `application_properties` in `preview` mode before applying changes. Check file lists and warnings. Repeating a path, package ID or device serial in `confirm` protects against accidental target selection, but does not authenticate a caller. Application property changes use APK Studio's normal project backup. Builds use the saved project and configured signing tools. Device management requires ADB and the intended device serial.

## Verification

With Qt Test installed, configure CMake with `-DBUILD_TESTING=ON`, build, then run `ctest --test-dir build -C Release -R McpTests --output-on-failure`. The default suite exercises real loopback sockets, the control panel, protocol handling, tool validation and a temporary workspace.

For the optional independent client test, put Node.js on PATH and set `APKSTUDIO_MCP_SDK` to an installed `@modelcontextprotocol/sdk` 1.x package directory containing `dist/esm/client`. The client inspects the checked-in test app in `tests/fixtures/hello`. Set `APKSTUDIO_APKTOOL` to the Apktool JAR and have Java on PATH to include decoding, rebuilding and cancellation tests. The client uses an ephemeral loopback port and a temporary project.

The optional device test requires both `APKSTUDIO_MCP_TEST_EMULATOR` (a disposable running emulator serial) and `APKSTUDIO_MCP_DEVICE_APK` (the absolute path to `tests/fixtures/hello/hello.apk` or another compatible signed build). It installs the package and writes a file in Downloads. Use a disposable emulator with ADB on PATH. Shut it down after testing.
