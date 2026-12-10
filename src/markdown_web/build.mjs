import {build} from 'esbuild'
import {readFile, writeFile, readdir} from 'node:fs/promises'
import {dirname, join} from 'node:path'
import {fileURLToPath} from 'node:url'
import {gzipSync} from 'node:zlib'

const root = dirname(fileURLToPath(import.meta.url))
const options = {
    absWorkingDir: root,
    bundle: true,
    write: false,
    minify: true,
    metafile: true,
    legalComments: 'none',
    target: ['safari16', 'chrome109'],
}
const [editor, boot] = await Promise.all([
    build({...options, entryPoints: ['editor.js']}),
    build({...options, entryPoints: ['boot.js']}),
])
const css = await readFile(join(root, 'editor.css'), 'utf8')
const packed = gzipSync(editor.outputFiles[0].contents, {level: 9}).toString('base64')
const bootstrap = boot.outputFiles[0].text.replace(/<\/script/gi, '<\\/script')
const bundles = new Set([editor, boot].flatMap(bundle => Object.keys(bundle.metafile.inputs))
    .filter(path => path.startsWith('node_modules/'))
    .map(path => /^(node_modules\/(?:@[^/]+\/)?[^/]+)/.exec(path)[1]))

const notices = []
for (const bundle of [...bundles].sort()) {
    const files = await readdir(join(root, bundle))
    const license = files.find(name => /^licen[cs]e(?:[.-]|$)/i.test(name))
    if (!license) throw new Error('License file missing from ' + bundle)
    notices.push(bundle.slice('node_modules/'.length) + '\n\n' + await readFile(join(root, bundle, license), 'utf8'))
}

const csp = "default-src 'none'; script-src 'nonce-zist-editor'; style-src 'unsafe-inline'; img-src data:"
const licenses = notices.join('\n\n')
const html = '<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">' +
    '<meta http-equiv="Content-Security-Policy" content="' + csp + '"><title>Zist Editor</title>' +
    '<style>' + css + '</style><main aria-label="Document editor"></main>' +
    '<script id="note-editor-bundle" type="application/octet-stream">' + packed + '</script>' +
    '<script nonce="zist-editor">' + bootstrap + '</script><!--\n' + licenses.replaceAll('-->', '--&gt;') + '\n--></html>\n'
if (html.length >= 1024 * 1024) throw new Error('The embedded editor exceeds the WebView2 document limit')
await writeFile(join(root, 'editor.html'), html)
await writeFile(join(root, 'LICENSES.txt'), licenses)
