import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { appendFileSync, readFileSync } from 'node:fs';
import { resolve } from 'node:path';

const environment = process.env.GITHUB_ENV;
function fixture(variable, name, url, expected) {
  const file = resolve('build', name);
  execFileSync('curl', ['-fsSL', '--retry', '3', '-o', file, url], { stdio: 'inherit' });
  const digest = createHash('sha256').update(readFileSync(file)).digest('hex');
  if (digest !== expected) throw new Error('Unexpected checksum for ' + name);
  appendFileSync(environment, variable + '=' + file + '\n');
}

fixture('APKSTUDIO_APKTOOL', 'apktool.jar',
  'https://github.com/iBotPeaches/Apktool/releases/download/v3.0.3/apktool_3.0.3.jar',
  'dbf930b076c6b9be08d57c449cacefc3bdd6b71ebd59b3066fc0e1f5b14f9423');
fixture('APKSTUDIO_SIGNER', 'signer.jar',
  'https://github.com/patrickfav/uber-apk-signer/releases/download/v1.3.0/uber-apk-signer-1.3.0.jar',
  'e1299fd6fcf4da527dd53735b56127e8ea922a321128123b9c32d619bba1d835');
appendFileSync(environment, 'APKSTUDIO_MCP_SDK=' + resolve('build/sdk/node_modules/@modelcontextprotocol/sdk') + '\n');
