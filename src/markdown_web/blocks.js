import {Facet, StateEffect, StateField} from '@codemirror/state'
import {Decoration, EditorView, WidgetType} from '@codemirror/view'
import {syntaxTree} from '@codemirror/language'
import MarkdownIt from 'markdown-it'

const parser = new MarkdownIt({html: false, linkify: true})
const focusChanged = StateEffect.define()
const settings = Facet.define({combine: values => values[0]})

parser.renderer.rules.link_open = (tokens, i, options, env, renderer) => {
    const token = tokens[i]
    token.attrSet('data-note-link', token.attrGet('href'))
    token.attrSet('href', '#')
    return renderer.renderToken(tokens, i, options)
}
parser.renderer.rules.image = (tokens, i, options, env, renderer) => {
    const token = tokens[i]
    token.attrSet('data-note-image', token.attrGet('src'))
    token.attrSet('alt', renderer.renderInlineAsText(token.children, options, env))
    token.attrs = token.attrs.filter(([name]) => name !== 'src')
    return renderer.renderToken(tokens, i, options)
}

/** Decode a Markdown character entity without evaluating HTML. */
export function decodeEntity(source) {
    return parser.utils.unescapeAll(source)
}

/** Extract the literal source of a Markdown code block without its container or fences. */
export function codeAtLine(state, line) {
    const {doc} = state
    const tokens = parser.parse(doc.toString(), {})
    const token = tokens.find(token => (token.type === 'fence' || token.type === 'code_block') &&
        token.map?.[0] === line - 1)
    if (token) return token.content
    const source = doc.line(line)
    let fallback = ''
    syntaxTree(state).iterate({from: source.from, to: source.to, enter(node) {
        if ((node.name !== 'FencedCode' && node.name !== 'CodeBlock') || doc.lineAt(node.from).number !== line) return
        fallback = node.node.getChildren('CodeText').map(part => doc.sliceString(part.from, part.to)).join('')
        return false
    }})
    return fallback
}

/** Check whether the caret or a selected range touches the Markdown source. */
export function isEditing(state, focused, from, to) {
    return focused && state.selection.ranges.some(range =>
        state.doc.lineAt(range.from).from <= to && state.doc.lineAt(range.to).to >= from)
}

/** Render a table or image without changing the editable document beneath it. */
class MarkdownBlock extends WidgetType {
    constructor(from, source, type, references, positions) {
        super()
        this.from = from
        this.source = source
        this.type = type
        this.references = references
        this.positions = positions
    }

    eq(other) {
        return this.from === other.from && this.source === other.source &&
            this.type === other.type && this.references === other.references
    }

    toDOM(view) {
        const wrapper = document.createElement('div')
        wrapper.className = 'note-rendered-' + this.type
        const template = document.createElement('template')
        template.innerHTML = parser.render(this.source + '\n\n' + this.references)
        const element = template.content.querySelector(this.type === 'table' ? 'table' : 'p')
        if (element) wrapper.append(element)
        for (const image of wrapper.querySelectorAll('img[data-note-image]')) {
            view.state.facet(settings).loadImage(image)
        }
        wrapper.addEventListener('mousedown', event => {
            if (event.button === 0 && !view.state.readOnly && event.target.closest('td,th,img')) {
                event.preventDefault()
            }
        })
        wrapper.addEventListener('click', event => {
            event.preventDefault()
            if (event.button !== 0) return
            const link = event.target.closest('[data-note-link]')
            const readOnly = view.state.readOnly
            if (link && (readOnly || event.metaKey || event.ctrlKey)) {
                view.state.facet(settings).openLink(link.dataset.noteLink, false)
            } else if (!readOnly && event.target.closest('td,th,img')) {
                const cell = event.target.closest('td,th')
                const position = cell ? this.positions[cell.parentElement.rowIndex]?.[cell.cellIndex] : null
                view.focus()
                view.dispatch({selection: {anchor: position ?? this.from},
                    effects: focusChanged.of(true), scrollIntoView: true})
            }
        })
        return wrapper
    }
}

/** Collect reference definitions so preview cells retain ordinary reference links. */
function referencesFor(tree, doc) {
    const references = []
    tree.iterate({enter(node) {
        if (node.name === 'LinkReference') references.push(doc.sliceString(node.from, node.to))
    }})
    return references.join('\n')
}

/** Build replacements for complete tables and standalone images outside the active range. */
function richBlocks(state, focused, tree, doc) {
    const decorations = [], references = referencesFor(tree, doc)
    tree.iterate({enter(node) {
        const type = node.name === 'Table' ? 'table' : node.name === 'Image' ? 'image' : null
        if (!type) return
        const from = doc.lineAt(node.from).from, to = doc.lineAt(node.to - 1).to
        if (type === 'image' && (doc.sliceString(from, node.from).trim() || doc.sliceString(node.to, to).trim())) return
        if (isEditing(state, focused && !state.readOnly, from, to)) return
        const positions = []
        if (type === 'table') {
            for (let row = node.node.firstChild; row; row = row.nextSibling) {
                if (row.name === 'TableHeader' || row.name === 'TableRow')
                    positions.push(row.getChildren('TableCell').map(cell => cell.from))
            }
        }
        const source = doc.sliceString(from, to)
        const widget = new MarkdownBlock(from, source, type, references, positions)
        decorations.push(Decoration.replace({widget, block: true}).range(from, to))
        return false
    }})
    return Decoration.set(decorations, true)
}

const blocks = StateField.define({
    create(state) {
        return {focused: false, decorations: richBlocks(state, false, syntaxTree(state), state.doc)}
    },
    update(value, tr) {
        const tree = syntaxTree(tr.state)
        let focused = value.focused
        for (const effect of tr.effects) if (effect.is(focusChanged)) focused = effect.value
        if (!tr.docChanged && !tr.selection && focused === value.focused && tree === syntaxTree(tr.startState)) return value
        return {focused, decorations: richBlocks(tr.state, focused, tree, tr.state.doc)}
    },
    provide: field => EditorView.decorations.from(field, value => value.decorations),
})

/** Add offline rich Markdown blocks with source-accurate click-to-edit. */
export function blockRendering(config) {
    return [
        settings.of(config),
        EditorView.focusChangeEffect.of((_state, focused) => focusChanged.of(focused)),
        blocks,
    ]
}
