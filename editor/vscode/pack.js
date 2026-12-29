'use strict';

// Build a reproducible local VSIX using only Node.js standard modules.
const fs = require('node:fs');
const path = require('node:path');
const { crc32, deflateRawSync } = require('node:zlib');
const pkg = require('./package.json');
const { bundledModules } = require('./project');

const files = [
  'package.json', 'README.md', 'extension.js', 'project.js', 'symbols.js', 'diagnostics.js',
  'language-configuration.json', 'syntaxes/rype.tmLanguage.json', 'snippets/rype.json',
  'rype-icon-theme.json'
];
const xml = text => text.replaceAll('&', '&amp;').replaceAll('<', '&lt;')
  .replaceAll('>', '&gt;').replaceAll('"', '&quot;');
const manifest = `<?xml version="1.0" encoding="utf-8"?>
<PackageManifest Version="2.0.0" xmlns="http://schemas.microsoft.com/developer/vsx-schema/2011"
    xmlns:d="http://schemas.microsoft.com/developer/vsx-schema-design/2011">
  <Metadata>
    <Identity Language="en-US" Id="${xml(pkg.name)}" Version="${xml(pkg.version)}" Publisher="${xml(pkg.publisher)}"/>
    <DisplayName>${xml(pkg.displayName)}</DisplayName>
    <Description xml:space="preserve">${xml(pkg.description)}</Description>
    <Categories>${xml(pkg.categories.join(','))}</Categories>
    <Properties>
      <Property Id="Microsoft.VisualStudio.Code.Engine" Value="${xml(pkg.engines.vscode)}"/>
    </Properties>
    <License>extension/LICENSE.txt</License>
    <Icon>extension/${xml(pkg.icon)}</Icon>
  </Metadata>
  <Installation><InstallationTarget Id="Microsoft.VisualStudio.Code"/></Installation>
  <Dependencies/>
  <Assets>
    <Asset Type="Microsoft.VisualStudio.Code.Manifest" Path="extension/package.json" d:Addressable="true"/>
    <Asset Type="Microsoft.VisualStudio.Services.Content.Details" Path="extension/README.md" d:Addressable="true"/>
    <Asset Type="Microsoft.VisualStudio.Services.Content.License" Path="extension/LICENSE.txt" d:Addressable="true"/>
    <Asset Type="Microsoft.VisualStudio.Services.Icons.Default" Path="extension/${xml(pkg.icon)}" d:Addressable="true"/>
  </Assets>
</PackageManifest>`;
const types = `<?xml version="1.0" encoding="utf-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
  <Default Extension="vsixmanifest" ContentType="text/xml"/>
  <Default Extension="json" ContentType="application/json"/>
  <Default Extension="js" ContentType="application/javascript"/>
  <Default Extension="exe" ContentType="application/octet-stream"/>
  <Default Extension="ryp" ContentType="text/plain"/>
  <Default Extension="png" ContentType="image/png"/>
  <Default Extension="md" ContentType="text/markdown"/>
  <Default Extension="txt" ContentType="text/plain"/>
</Types>`;

// Classic ZIP is sufficient for this small, fixed set of extension assets.
function buildVSIX() {
  if (!crc32) throw new Error('Packaging requires Node.js 22.2 or later.');
  const entries = [
    ['[Content_Types].xml', Buffer.from(types)],
    ['extension.vsixmanifest', Buffer.from(manifest)],
    ['extension/LICENSE.txt', fs.readFileSync(path.join(__dirname, '../../LICENSE'))],
    ['extension/' + pkg.icon, fs.readFileSync(path.join(__dirname, '../../RYPE.png'))],
    ['extension/bin/rype.exe', fs.readFileSync(path.join(__dirname, '../../target/release/rype.exe'))],
    ...[...bundledModules.values()].map(name => [
      'extension/src/' + name, fs.readFileSync(path.join(__dirname, '../../src', name))
    ]),
    ...files.map(name => ['extension/' + name, fs.readFileSync(path.join(__dirname, name))])
  ];
  const records = [], directory = [];
  let offset = 0;
  for (const [filename, data] of entries) {
    const name = Buffer.from(filename);
    const compressed = deflateRawSync(data, { level: 9 });
    const local = Buffer.alloc(30);
    local.writeUInt32LE(0x04034b50);
    local.writeUInt16LE(20, 4); // ZIP 2.0
    local.writeUInt16LE(0x800, 6); // UTF-8 filenames
    local.writeUInt16LE(8, 8); // DEFLATE
    local.writeUInt16LE(33, 12); // 1980-01-01, independent of checkout time
    local.writeUInt32LE(crc32(data), 14);
    local.writeUInt32LE(compressed.length, 18);
    local.writeUInt32LE(data.length, 22);
    local.writeUInt16LE(name.length, 26);
    records.push(local, name, compressed);

    const central = Buffer.alloc(46);
    central.writeUInt32LE(0x02014b50);
    central.writeUInt16LE(20, 4);
    local.copy(central, 6, 4); // Shared fields from version through extra length.
    central.writeUInt32LE(offset, 42);
    directory.push(central, name);
    offset += local.length + name.length + compressed.length;
  }
  const index = Buffer.concat(directory);
  const end = Buffer.alloc(22);
  end.writeUInt32LE(0x06054b50);
  end.writeUInt16LE(entries.length, 8);
  end.writeUInt16LE(entries.length, 10);
  end.writeUInt32LE(index.length, 12);
  end.writeUInt32LE(offset, 16);
  return Buffer.concat([...records, index, end]);
}

if (require.main === module) {
  // A development host loads package.json directly from this directory.
  fs.copyFileSync(path.join(__dirname, '../../RYPE.png'), path.join(__dirname, pkg.icon));
  const output = path.join(__dirname, pkg.name + '-' + pkg.version + '.vsix');
  fs.writeFileSync(output, buildVSIX());
  console.log(output);
}

module.exports = { buildVSIX };
