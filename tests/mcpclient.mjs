// Optional independent interoperability test. The Qt runner supplies a temporary
// project directory, an ephemeral port and isolated application settings.
import assert from 'node:assert/strict';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';
import { setTimeout as sleep } from 'node:timers/promises';
import { stat } from 'node:fs/promises';

const sdk = file => import(pathToFileURL(join(process.env.APKSTUDIO_MCP_SDK, 'dist/esm/client', file)));
const { Client } = await sdk('index.js');
const { StreamableHTTPClientTransport } = await sdk('streamableHttp.js');
const [endpoint, dir] = process.argv.slice(2);
const client = new Client({ name: 'studio-client-test', version: '1.0.0' });
const transport = new StreamableHTTPClientTransport(new URL(endpoint));
async function call(name, args = {}) {
  const reply = await client.callTool({ name, arguments: args });
  assert.ok(!reply.isError, JSON.stringify(reply.content));
  const data = JSON.parse(reply.content[0].text);
  assert.deepEqual(data, reply.structuredContent);
  return data;
}
async function job(name, args) {
  const { jobId } = await call(name, args);
  assert.ok(jobId);
  for (let i = 0; i < 600; ++i) {
    const task = await call('task_status', { jobId });
    if (task.status !== 'running') {
      assert.equal(task.status, 'succeeded', JSON.stringify(task));
      return task.result;
    }
    await sleep(100);
  }
  throw new Error('Timed out waiting for ' + name);
}

try {
  await client.connect(transport);
  await client.ping();
  const { tools } = await client.listTools();
  assert.ok(tools.some(t => t.name === 'editor_read'));
  assert.ok(tools.every(t => t.description && t.inputSchema.type === 'object'));
  const [workspace, commands] = await Promise.all([call('workspace_state'), call('command_list', { limit: 500 })]);
  assert.equal(workspace.busy, false);
  assert.ok(commands.items.length > 30);
  console.log(tools.length, 'tools and', commands.items.length, 'desktop commands');
  const serial = process.env.APKSTUDIO_MCP_TEST_EMULATOR;
  if (serial) {
    // Use only an explicitly selected, disposable emulator and a compatible test copy.
    assert.match(serial, /^emulator-[0-9]+$/);
    const file = process.env.APKSTUDIO_MCP_DEVICE_APK;
    const { devices } = await job('devices_list');
    assert.ok(devices.some(d => d.serial === serial && d.state === 'device'));
    const { apks } = await job('package_inspect', { paths: [file] });
    const pkg = apks[0].package;
    assert.ok((await job('package_install', { serial, paths: [file] })).installed);
    const rows = await job('device_apps', { serial, kind: 'user', query: pkg });
    assert.ok(rows.items.some(row => row.package === pkg));
    const info = await job('device_apps', { serial, package: pkg });
    assert.equal(info.details.name, apks[0].name);
    const folder = join(dir, 'pulled');
    await job('device_pull_package', { serial, package: pkg, output: folder });
    const { readFile, readdir } = await import('node:fs/promises');
    const base = (await readdir(folder)).find(name => name.endsWith('.apk'));
    assert.ok(base);
    assert.ok((await readFile(file)).equals(await readFile(join(folder, base))));
    const remote = '/sdcard/Download/studio-mcp-' + process.pid + '.apk';
    await job('device_transfer', { direction: 'push', serial, path: file, remote, confirm: remote });
    const files = await job('device_files', { serial, remote: '/sdcard/Download' });
    assert.ok(files.items.some(entry => remote.endsWith('/' + entry.name)));
    const copy = join(dir, 'transfer.apk');
    await job('device_transfer', { direction: 'pull', serial, path: copy, remote });
    assert.ok((await readFile(file)).equals(await readFile(copy)));
    console.log('Device inventory, install, metadata, package pull, directory listing and bidirectional transfer passed');
  }
  const apk = process.env.APKSTUDIO_TEST_APK;
  if (apk) {
    const { apks } = await job('package_inspect', { paths: [apk] });
    assert.ok(apks[0].package);
    const manifest = await job('apk_contents', { path: apk, view: 'xml', query: 'manifest' });
    assert.ok(manifest.items.length > 0);
    const methods = await job('apk_contents', { path: apk, view: 'methods', limit: 4 });
    assert.ok(methods.items.length > 0);
    const broken = await call('apk_contents', { path: apk, view: 'instructions', method: 999999 });
    let failed;
    do {
      await sleep(50);
      failed = await call('task_status', {jobId: broken.jobId});
    } while (failed.status === 'running');
    assert.equal(failed.status, 'failed');
    assert.ok(failed.result.error);
    if (process.env.APKSTUDIO_APKTOOL) {
      const { output } = await job('apk_decode', { path: apk, output: join(dir,'decoded') });
      assert.ok((await call('project_open', { path: output })).buildable);
      assert.ok((await call('manifest_launchers')).items.length > 0);
      const properties = await job('application_properties');
      assert.equal(properties.package, apks[0].package);
      const preview = await job('application_properties', { mode: 'preview', label: 'Preview name' });
      assert.ok(preview.files.length > 0);
      const symbols = await job('smali_lookup', { mode: 'symbols', symbol: 'onCreate', limit: 5 });
      assert.ok(symbols.items.length);
      const info = await call('editor_open', { path: symbols.items[0].path, line: symbols.items[0].line });
      assert.ok(info.lines);
      const select = await call('editor_select', { path: info.path, start: 0, end: 5 });
      assert.equal(select.selectionEnd, 5);
      const resources = await call('project_resources', { query: '@string/', limit: 2 });
      assert.equal(resources.items.length, 2);
      const uses = await job('resource_uses', { key: resources.items[0].key });
      assert.ok(Array.isArray(uses.items));
      const { output: built } = await job('project_build');
      assert.ok((await stat(built)).size > 0);
      const result = await job('package_inspect', { paths: [built] });
      assert.equal(result.apks[0].package, apks[0].package);
      const queued = await call('project_build');
      const blocked = await client.callTool({ name: 'project_build', arguments: {} });
      assert.equal(blocked.isError, true);
      assert.equal((await call('task_cancel', { jobId: queued.jobId })).requested, true);
      let status;
      do {
        await sleep(100);
        status = await call('task_status', { jobId: queued.jobId });
      } while (status.status === 'running');
      assert.equal(status.status, 'cancelled');
      console.log('Inspected, decoded, opened, previewed, indexed, rebuilt and re-inspected', apks[0].name);
    }
  }
} finally {
  await client.close();
}
