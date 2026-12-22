# Work with the local MCP server

## Connect and discover

Prefer an already connected APK Studio client. Otherwise, on a trusted computer open **View → MCP server** in APK Studio, choose a free port and select **Start server**. Use **Copy configuration** or the displayed URL. The default is `http://127.0.0.1:8765/mcp` over Streamable HTTP. Preserve other servers when configuring a client. An example for clients using `mcpServers` follows.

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

There is no access token. Other local processes can control the workspace and attached devices while it runs. Keep the endpoint on loopback. Do not forward it to a remote agent. Closing the panel leaves the server running. If you started it for a temporary task, finish or cancel your jobs and stop the server afterward. Leave a pre-existing session as found.

1. Use the client's initialization and `tools/list` support. Resolve any client-specific prefix to the actual tool name. Follow each input schema and omit unused keys. Examples below use `tool_name JSON-arguments` notation for MCP calls, not shell commands.
2. Read `workspace_state {}`. Check `activeProject`, `activeTab`, `tabs[].modified`, `editor`, `busy`, `indexing` and `modal`. Avoid changing context while the user has a modal open. Inspect `tools_status {}` for Java, Apktool, signer, JADX and ADB availability.
3. Use absolute local paths without symlinks or junctions for package inputs and outputs. New outputs need an existing parent and an unused name. Replace all example paths, job IDs and serials with real values.

## Handle direct replies, jobs and errors

- Check transport and JSON-RPC errors first. Then check `isError`. Read `structuredContent` or parse the first text content block as JSON. A successful tool call can still carry an unfinished job.
- For every submission returning `jobId`, poll `task_status {"jobId":"RETURNED_ID"}` with that exact ID. One IDE job runs at a time. Allow time between requests, starting around 250 ms and backing off for builds. On `succeeded` use `result`. On `failed` inspect `result.error` and, if needed, `console_read {"lines":30}`. Treat `cancelled` separately.
- On timeout, inspect the same job and workspace before retrying. If it is still running, report that state and retain the ID. Cancel only the intended job via `task_cancel {"jobId":"RETURNED_ID"}` and keep polling until terminal. Cancellation cannot undo completed side effects. Only the last 12 jobs survive until the server stops.
- For `items` with `more:true`, request the next page with the same filters and `offset` increased by the returned row count. Use `limit` from 1 to 500, default 100. Stop if there is no progress. A paged background tool starts a new job per page. Narrow the query if results are too large.
- `queued:true` means a UI action was scheduled. It supplies no job outcome. Prefer dedicated tools for unattended work. For UI-only tasks use `command_list {"query":"Outline"}`, check the live enabled and checked states, then `command_run` with the returned `id`. Verify the resulting state before repeating a toggle.

## Inspect an APK without creating a project

For each call in the following examples, wait for the job to finish before using its result.

```text
package_inspect {"paths":["/work/hello.apk"]}
apk_contents {"path":"/work/hello.apk","view":"files","query":".dex"}
apk_contents {"path":"/work/hello.apk","view":"xml","entry":"AndroidManifest.xml","query":"android:label"}
apk_contents {"path":"/work/hello.apk","view":"resources","query":"app_name","limit":20}
```

Use the [inspection field guide](cli.md#inspect-or-compare-packages) for `apks`, certificate fingerprints and `validation`. XML results are filtered lines. For resources compare `type`, `name`, `config` and `value`. A launcher may override the application label. Use `package_open` with `paths` to display the inspector if the user wants it open.

To identify a method, use a DEX entry returned by `files`. Select the correct `owner` and full `signature` from `methods`. In the second call substitute the returned numeric `index` for the example value 0. It is local to that DEX, independent of the row's position in filtered results.

```text
apk_contents {"path":"/work/hello.apk","view":"methods","entry":"classes.dex","query":"onCreate"}
apk_contents {"path":"/work/hello.apk","view":"instructions","entry":"classes.dex","method":0}
```

The `java` view takes the same method index and needs JADX. Treat generated Java as an approximation. Other views include `classes`, `fields` and `strings`. A string's `uses` counts direct instruction uses. Missing direct uses do not establish that a string is unused.

## Split archives and standalone DEX

MCP `paths` accepts explicit APK files or a single archive. Expand a local directory into an explicit, reviewed list. For individual `apk_contents` calls extract an archive first.

```text
package_extract {"paths":["/work/demo.apks"],"output":"/work/parts"}
package_inspect {"paths":["/work/parts/part-1.apk","/work/parts/part-2.apk"]}
```

For an authorized [split merge](cli.md#extract-or-merge-splits) use `package_merge` with the checked `paths` and a fresh `output` ending in `.apk`. Inspect the merged result. For direct installation, see [device workflows](devices.md).

For a [standalone DEX](cli.md#round-trip-one-dex-file), call `dex_convert` with `mode:"open"`, the DEX `path` and new workspace `output`. After saving edits use `mode:"build"`, the workspace `path` and new `.dex` output. Follow the same job protocol for both operations.
