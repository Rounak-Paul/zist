import {HighlightStyle, StreamLanguage, syntaxHighlighting} from '@codemirror/language'
import {tags} from '@lezer/highlight'
import {cpp} from '@codemirror/lang-cpp'
import {css} from '@codemirror/lang-css'
import {go} from '@codemirror/lang-go'
import {html} from '@codemirror/lang-html'
import {java} from '@codemirror/lang-java'
import {javascript} from '@codemirror/lang-javascript'
import {json} from '@codemirror/lang-json'
import {python} from '@codemirror/lang-python'
import {rust} from '@codemirror/lang-rust'
import {sql} from '@codemirror/lang-sql'
import {xml} from '@codemirror/lang-xml'
import {yaml} from '@codemirror/lang-yaml'
import {csharp, kotlin, shader} from '@codemirror/legacy-modes/mode/clike'
import {cmake} from '@codemirror/legacy-modes/mode/cmake'
import {diff} from '@codemirror/legacy-modes/mode/diff'
import {dockerFile} from '@codemirror/legacy-modes/mode/dockerfile'
import {lua} from '@codemirror/legacy-modes/mode/lua'
import {properties} from '@codemirror/legacy-modes/mode/properties'
import {ruby} from '@codemirror/legacy-modes/mode/ruby'
import {shell} from '@codemirror/legacy-modes/mode/shell'
import {swift} from '@codemirror/legacy-modes/mode/swift'
import {toml} from '@codemirror/legacy-modes/mode/toml'

const languages = new Map()
for (const [names, create] of [
    ['c cpp c++ cc cxx h hh hpp hxx', cpp],
    ['cmake', () => StreamLanguage.define(cmake)],
    ['css scss', css],
    ['go golang', go],
    ['html htm', html],
    ['xml svg', xml],
    ['java', java],
    ['js javascript mjs cjs node', javascript],
    ['jsx', () => javascript({jsx: true})],
    ['ts typescript mts cts', () => javascript({typescript: true})],
    ['tsx', () => javascript({typescript: true, jsx: true})],
    ['json jsonc geojson', json],
    ['py python python3', python],
    ['rs rust', rust],
    ['sql sqlite mysql postgres postgresql', sql],
    ['yaml yml', yaml],
    ['sh bash shell zsh console', () => StreamLanguage.define(shell)],
    ['cs csharp c#', () => StreamLanguage.define(csharp)],
    ['glsl vert frag geom comp shader', () => StreamLanguage.define(shader)],
    ['hlsl hlsli', cpp],
    ['kt kotlin', () => StreamLanguage.define(kotlin)],
    ['swift', () => StreamLanguage.define(swift)],
    ['lua', () => StreamLanguage.define(lua)],
    ['rb ruby', () => StreamLanguage.define(ruby)],
    ['toml', () => StreamLanguage.define(toml)],
    ['ini properties', () => StreamLanguage.define(properties)],
    ['docker dockerfile', () => StreamLanguage.define(dockerFile)],
    ['diff patch', () => StreamLanguage.define(diff)],
]) {
    let parser
    const get = () => parser ??= create()
    for (const name of names.split(' ')) languages.set(name, get)
}

/** Resolve a fenced language locally while leaving unknown languages as literal code. */
export function codeLanguage(info) {
    const name = info.trim().split(/\s+/, 1)[0].toLowerCase()
    const parser = languages.get(name)?.()
    return parser?.language ?? parser ?? null
}

/** Choose source highlighting from the filename or extension. */
export function fileLanguage(filename) {
    const name = filename.toLowerCase()
    if (name === 'cmakelists.txt') return codeLanguage('cmake')
    if (name === '.bashrc' || name === '.bash_profile' || name === '.zshrc') return codeLanguage('sh')
    if (/^(?:dockerfile|containerfile)(?:\.|$)/.test(name)) return codeLanguage('dockerfile')
    const separator = name.lastIndexOf('.')
    return separator > 0 ? codeLanguage(name.slice(separator + 1)) : null
}

/** Apply stable token classes to the parsed languages nested inside Markdown fences. */
export const codeHighlighting = syntaxHighlighting(HighlightStyle.define([
    {tag: [tags.keyword, tags.operatorKeyword, tags.modifier], class: 'syntax-keyword'},
    {tag: [tags.string, tags.special(tags.string), tags.regexp], class: 'syntax-string'},
    {tag: [tags.number, tags.bool, tags.null, tags.atom], class: 'syntax-number'},
    {tag: [tags.comment, tags.docComment], class: 'syntax-comment'},
    {tag: [tags.typeName, tags.className, tags.namespace, tags.tagName], class: 'syntax-type'},
    {tag: [tags.definition(tags.function(tags.variableName)), tags.function(tags.variableName),
        tags.attributeName, tags.propertyName], class: 'syntax-name'},
    {tag: [tags.operator, tags.punctuation], class: 'syntax-punctuation'},
]))
