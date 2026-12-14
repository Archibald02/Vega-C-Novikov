// Assemble the portable Windows app from an extracted official Electron distribution.
const fs = require('node:fs')
const path = require('node:path')
const root = path.resolve(__dirname, '../..')
const dist = process.argv[2] || path.join(__dirname, 'node_modules/electron/dist')
const worker = process.argv[3] || path.join(root, 'build-desktop/Release/quant_worker.exe')
const out = path.join(root, 'build-desktop/QuantPriceLive')
const app = path.join(out, 'resources/app')
if (!fs.existsSync(path.join(dist, 'electron.exe'))) throw Error('Windows x64 Electron required')
if (fs.existsSync(out)) throw Error('Use a clean build-desktop/QuantPriceLive output directory')
fs.cpSync(dist, out, { recursive: true })
fs.renameSync(path.join(out, 'electron.exe'), path.join(out, 'QuantPriceLive.exe'))
fs.rmSync(path.join(out, 'resources/default_app.asar'), { force: true })
fs.mkdirSync(app, { recursive: true })
for (const name of ['dist', 'main.cjs', 'preload.cjs', 'engine.cjs'])
  fs.cpSync(path.join(__dirname, name), path.join(app, name), { recursive: true })
const { version, main, name } = require('./package.json')
fs.writeFileSync(path.join(app, 'package.json'), JSON.stringify({ version, main, name }))
fs.copyFileSync(worker, path.join(out, 'resources/quant_worker.exe'))
fs.copyFileSync(path.join(root, 'docs/defense/example.sma'), path.join(app, 'example.sma'))
fs.copyFileSync(
  path.join(root, 'app/certificates/russian_trusted_root_ca.pem'),
  path.join(app, 'moex.pem'),
)
fs.copyFileSync(path.join(root, 'LICENSE'), path.join(out, 'LICENSE-QPL.txt'))
fs.copyFileSync(path.join(__dirname, 'WINDOWS.txt'), path.join(out, 'README.txt'))
for (const pkg of ['react', 'react-dom', 'scheduler', 'zod'])
  fs.copyFileSync(
    path.join(__dirname, 'node_modules', pkg, 'LICENSE'),
    path.join(out, 'LICENSE-' + pkg + '.txt'),
  )
fs.writeFileSync(
  path.join(out, 'START_OFFLINE.cmd'),
  '@echo off\r\nstart "" "%~dp0QuantPriceLive.exe" --offline\r\n',
)
