import {EditorState, Prec} from '@codemirror/state'
import {Decoration, EditorView, ViewPlugin, WidgetType, drawSelection, keymap} from '@codemirror/view'
import {defaultKeymap, history, historyKeymap} from '@codemirror/commands'
import {syntaxTree} from '@codemirror/language'
import {markdown} from '@codemirror/lang-markdown'
import {GFM, Subscript, Superscript} from '@lezer/markdown'
import {blockRendering, decodeEntity, isEditing} from './blocks.js'
import {codeLanguage, codeHighlighting} from './code.js'
import {sourceExtensions} from './source.js'
import {codeBlocksExtension, codeBounds} from './fences.js'

const hidden = Decoration.replace({})
const markerNames = new Set(['EmphasisMark', 'StrikethroughMark', 'CodeMark', 'HeaderMark',
    'QuoteMark', 'CodeInfo', 'SubscriptMark', 'SuperscriptMark'])
const inlineStyles = {StrongEmphasis: 'strong', Emphasis: 'emphasis', Strikethrough: 'strike',
    InlineCode: 'inline-code', Subscript: 'subscript', Superscript: 'superscript'}
const wikiPattern = /(!?)\[\[([^\]\n|]+)(?:\|([^\]\n]+))?\]\]/g
const textEncoder = new TextEncoder()

/** Paint a short structural marker without changing the Markdown buffer. */
class Marker extends WidgetType {
    constructor(text, style) {
        super()
        this.text = text
        this.style = style
    }

    eq(other) { return this.text === other.text && this.style === other.style }

    toDOM() {
        const span = document.createElement('span')
        span.className = this.style
        span.textContent = this.text
        return span
    }
}

/** Toggle one Markdown task marker in the document so Undo works normally. */
class Task extends Marker {
    constructor(from, checked) {
        super(checked ? '☑' : '☐', 'note-task')
        this.from = from
        this.checked = checked
    }

    eq(other) { return super.eq(other) && this.from === other.from }

    toDOM(view) {
        const button = document.createElement('button')
        button.type = 'button'
        button.className = this.style
        button.textContent = this.text
        button.setAttribute('aria-label', this.checked ? 'Uncheck task' : 'Check task')
        button.setAttribute('aria-pressed', String(this.checked))
        button.disabled = view.state.readOnly
        button.addEventListener('mousedown', event => event.preventDefault())
        button.addEventListener('click', () => view.dispatch({changes: {
            from: this.from + 1, to: this.from + 2, insert: this.checked ? ' ' : 'x',
        }}))
        return button
    }
}

/** Show an inline image and let a normal click move the caret to its source. */
class InlineImage extends WidgetType {
    constructor(from, target, alt, wiki = false) {
        super()
        this.from = from
        this.target = target
        this.alt = alt
        this.wiki = wiki
    }

    eq(other) {
        return this.from === other.from && this.target === other.target &&
            this.alt === other.alt && this.wiki === other.wiki
    }

    toDOM(view) {
        const image = document.createElement('img')
        image.className = 'note-inline-image'
        image.alt = this.alt
        image.dataset.noteImage = this.target
        loadImage(image, this.wiki)
        image.addEventListener('mousedown', event => event.preventDefault())
        image.addEventListener('click', () => {
            if (view.state.readOnly) return
            view.dispatch({selection: {anchor: this.from}, scrollIntoView: true})
            view.focus()
        })
        return image
    }
}

/** Number logical code lines from one, leaving fence markers unnumbered. */
function codeLines(node, doc, firstVisible, lastVisible, line, edits) {
    const {first, last, start, end} = codeBounds(node, doc)
    for (let row = Math.max(first.number, firstVisible); row <= Math.min(last.number, lastVisible); ++row) {
        const source = doc.line(row)
        if (row >= start && row <= end) {
            line(source.from, 'note-code note-code-numbered', {'data-code-line': String(row - start + 1)})
        } else {
            line(source.from, edits(source.from, source.to) ? 'note-code note-code-markup' :
                'note-code note-code-markup note-code-markup-idle')
        }
    }
}

/** Format Markdown in the editable document, revealing syntax near the caret. */
function decorate(view) {
    const {state} = view, {doc} = state
    const decorations = []
    const tree = syntaxTree(state)
    const edits = (from, to) => isEditing(state, view.hasFocus && !state.readOnly, from, to)
    const line = (from, name, attributes) =>
        decorations.push(Decoration.line({class: name, attributes}).range(doc.lineAt(from).from))
    const mark = (from, to, name, attributes) => {
        if (from < to) decorations.push(Decoration.mark({class: name, attributes}).range(from, to))
    }
    const hide = (from, to) => {
        if (from < to) decorations.push(hidden.range(from, to))
    }
    const replace = (from, to, text, style) => {
        if (from < to) decorations.push(Decoration.replace({widget: new Marker(text, style)}).range(from, to))
    }

    const references = new Map()
    tree.iterate({enter(node) {
        if (node.name !== 'LinkReference') return
        const name = node.node.getChild('LinkLabel'), url = node.node.getChild('URL')
        if (!name || !url) return
        const key = doc.sliceString(name.from + 1, name.to - 1).trim().toLowerCase()
        if (!references.has(key)) references.set(key, doc.sliceString(url.from, url.to))
    }})

    for (const {from, to} of view.visibleRanges) {
        const firstLine = doc.lineAt(from), lastLine = doc.lineAt(to)
        const wikiRanges = []
        const visible = doc.sliceString(firstLine.from, lastLine.to)
        for (const match of visible.matchAll(wikiPattern)) {
            const start = firstLine.from + match.index, end = start + match[0].length
            let code = false
            for (let node = tree.resolveInner(start, 1); node; node = node.parent) {
                if (['InlineCode', 'FencedCode', 'CodeBlock'].includes(node.name)) { code = true; break }
            }
            if (code) continue
            wikiRanges.push({start, end})
            const [, embed, target, alias] = match
            if (embed) {
                if (!edits(start, end)) decorations.push(Decoration.replace({
                    widget: new InlineImage(start, target.trim(), alias || target, true),
                }).range(start, end))
                continue
            }
            const label = alias ? end - 2 - alias.length : start + 2
            mark(label, end - 2, 'note-link', {'data-note-link': target.trim(), 'data-note-wiki': 'true'})
            if (!edits(start, end)) {
                hide(start, label)
                hide(end - 2, end)
            }
        }

        tree.iterate({from, to, enter(node) {
            const {name} = node
            if (wikiRanges.some(range => range.start < node.to && range.end > node.from) &&
                (name === 'Link' || name === 'LinkMark')) return false
            const heading = /^(?:ATX|Setext)Heading([1-6])$/.exec(name)
            if (heading) line(node.from, 'note-heading-' + heading[1])
            if (name === 'FencedCode' || name === 'CodeBlock') {
                codeLines(node, doc, firstLine.number, lastLine.number, line, edits)
            }
            if (name === 'Table') {
                let row = Math.max(firstLine.number, doc.lineAt(node.from).number)
                const last = Math.min(lastLine.number, doc.lineAt(Math.max(node.from, node.to - 1)).number)
                for (; row <= last; ++row) line(doc.line(row).from, 'note-table-source')
            }
            const style = inlineStyles[name]
            if (style) mark(node.from, node.to, 'note-' + style)
            if (name === 'Blockquote') {
                let row = Math.max(firstLine.number, doc.lineAt(node.from).number)
                const last = Math.min(lastLine.number, doc.lineAt(node.to - 1).number)
                for (; row <= last; ++row) line(doc.line(row).from, 'note-quote')
                const first = doc.lineAt(node.from)
                const callout = /^>\s*\[!([a-z]+)\]/i.exec(doc.sliceString(node.from, first.to))
                if (callout && !edits(node.from, first.to)) {
                    const start = node.from + callout[0].indexOf('[')
                    replace(start, node.from + callout[0].length, callout[1].toUpperCase(), 'note-callout')
                }
            }
            if (name === 'HorizontalRule' && !edits(node.from, node.to)) {
                line(node.from, 'note-rule')
                hide(node.from, node.to)
            }
            if (name === 'Link' || name === 'Autolink') {
                const brackets = node.node.getChildren('LinkMark'), url = node.node.getChild('URL')
                const ref = node.node.getChild('LinkLabel')
                if (name === 'Autolink' && !brackets.length) {
                    const label = doc.sliceString(node.from, node.to)
                    mark(node.from, node.to, 'note-link', {'data-note-link': label})
                    return
                }
                if (brackets.length < 2) return
                const labelStart = brackets[0].to, labelEnd = brackets[1].from
                const key = (ref ? doc.sliceString(ref.from + 1, ref.to - 1) : doc.sliceString(labelStart, labelEnd))
                    .trim().toLowerCase()
                const target = url ? doc.sliceString(url.from, url.to) : references.get(key)
                if (target) {
                    mark(labelStart, labelEnd, 'note-link', {'data-note-link': target})
                    if (!edits(node.from, node.to)) {
                        hide(node.from, labelStart)
                        hide(labelEnd, node.to)
                    }
                }
            }
            if (name === 'URL' && node.node.parent?.name === 'Paragraph') {
                mark(node.from, node.to, 'note-link', {'data-note-link': doc.sliceString(node.from, node.to)})
            }
            if (name === 'Image') {
                const url = node.node.getChild('URL')
                const text = doc.lineAt(node.from)
                const standalone = !doc.sliceString(text.from, node.from).trim() &&
                    !doc.sliceString(node.to, doc.lineAt(node.to).to).trim()
                if (url && !standalone && !edits(node.from, node.to) && text.number === doc.lineAt(node.to).number) {
                    const label = node.node.getChildren('LinkMark')
                    if (label.length > 1) decorations.push(Decoration.replace({
                        widget: new InlineImage(node.from, doc.sliceString(url.from, url.to),
                            doc.sliceString(label[0].to, label[1].from)),
                    }).range(node.from, node.to))
                    return false
                }
            }
            if (edits(node.from, node.to)) return
            if (name === 'TaskMarker') {
                decorations.push(Decoration.replace({widget: new Task(node.from, doc.sliceString(node.from, node.to) !== '[ ]')})
                    .range(node.from, node.to))
            } else if (name === 'ListMark' && doc.sliceString(node.from, node.to).length === 1) {
                replace(node.from, node.to, '•', 'note-marker')
            } else if (markerNames.has(name) && doc.lineAt(node.from).number === doc.lineAt(node.to).number) {
                let end = node.to
                if ((name === 'HeaderMark' || name === 'QuoteMark') && doc.sliceString(end, end + 1) === ' ') ++end
                hide(node.from, end)
            } else if (name === 'Escape') {
                hide(node.from, node.from + 1)
            } else if (name === 'Entity') {
                const source = doc.sliceString(node.from, node.to)
                const value = decodeEntity(source)
                if (value !== source) replace(node.from, node.to, value, 'note-entity')
            }
        }})
    }
    return Decoration.set(decorations, true)
}

const livePreview = ViewPlugin.fromClass(class {
    constructor(view) { this.decorations = decorate(view) }

    update(update) {
        if (update.docChanged || update.selectionSet || update.viewportChanged || update.focusChanged ||
            syntaxTree(update.startState) !== syntaxTree(update.state)) this.decorations = decorate(update.view)
    }
}, {decorations: plugin => plugin.decorations})

const documents = new Map()
const images = new Map()
const pendingCopies = new Map()
let current = 0
let copyRequest = 0

/** Send one typed event through Causality's local editor bridge. */
function send(event) {
    window.causality?.postMessage(JSON.stringify(event))
}

/** Copy code through the native clipboard and wait for the matching acknowledgment. */
function copyCode(text) {
    const request = ++copyRequest
    const id = current
    return new Promise(resolve => {
        const timeout = setTimeout(() => {
            pendingCopies.delete(request)
            resolve(false)
        }, 1800)
        pendingCopies.set(request, {id, timeout, resolve})
        send({type: 'copy-code', id, request, text})
    })
}

/** Follow an in-document heading fragment or ask the host to open the linked file. */
function openLink(target, wiki) {
    if (!target.startsWith('#')) {
        send({type: 'link', id: current, target, wiki})
        return
    }
    let fragment
    try { fragment = decodeURIComponent(target.slice(1)).toLowerCase() } catch { return }
    const {state} = view, counts = new Map()
    let position
    syntaxTree(state).iterate({enter(node) {
        if (position != null || !/^(?:ATX|Setext)Heading[1-6]$/.test(node.name)) return
        const title = state.doc.lineAt(node.from).text.trim().replace(/^#{1,6}\s+|\s+#+$/g, '')
        const slug = title.toLowerCase().replace(/[^\p{L}\p{N}\s_-]/gu, '').replace(/\s+/g, '-')
        const count = counts.get(slug) || 0
        counts.set(slug, count + 1)
        if (fragment === (count ? slug + '-' + count : slug)) position = node.from
    }})
    if (position != null) view.dispatch({effects: EditorView.scrollIntoView(position, {y: 'start', yMargin: 14})})
}

/** Apply an asset response without loading anything from the network. */
function setImage(image, uri) {
    if (uri) image.src = uri
    else image.classList.add('note-image-unavailable')
}

/** Request bounded, project-local image bytes from the native host. */
function loadImage(image, wiki = false) {
    const target = image.dataset.noteImage
    const key = JSON.stringify([current, target, wiki])
    const existing = images.get(key)
    if (existing) {
        if (existing.waiting) existing.waiting.push(image)
        else setImage(image, existing.uri)
        return
    }
    if (images.size >= 32) {
        for (const [name, entry] of images) {
            if (!entry.waiting) { images.delete(name); break }
        }
    }
    if (!target || images.size >= 32) return setImage(image, '')
    images.set(key, {waiting: [image]})
    send({type: 'image', id: current, target, wiki})
}

/** Give the host the latest text even when Save or Close races a change event. */
function snapshot(id, action) {
    const note = id === current ? view.state : documents.get(id)?.state
    if (!note || (note.readOnly && action === 'save')) return
    send({type: 'snapshot', id, action, text: note.readOnly ? '' : note.doc.toString()})
}

const view = new EditorView({parent: document.querySelector('main')})

/** Keep Markdown preview and link behavior scoped to Markdown documents. */
function markdownExtensions() {
    return [
        EditorView.lineWrapping,
        markdown({extensions: [GFM, Subscript, Superscript], codeLanguages: codeLanguage}),
        blockRendering({loadImage, openLink}),
        codeBlocksExtension(copyCode),
        livePreview,
        EditorView.domEventHandlers({click(event) {
            if (!view.state.readOnly && !event.metaKey && !event.ctrlKey) return false
            const node = event.target.closest?.('[data-note-link]')
            if (!node) return false
            openLink(node.dataset.noteLink, !!node.dataset.noteWiki)
            return true
        }}),
    ]
}

/** Create Markdown or source editing state on the same document surface. */
function openState({text, limit, filename, markdown: isMarkdown, readOnly}) {
    return EditorState.create({doc: text, extensions: [
        history(), drawSelection(), codeHighlighting,
        EditorView.contentAttributes.of({'aria-label': filename, ...(readOnly ? {tabindex: '0'} : {})}),
        Prec.highest(keymap.of([
            {key: 'Mod-s', run() { snapshot(current, 'save'); return true }},
            {key: 'Mod-w', run() { snapshot(current, 'close-tab'); return true }},
        ])),
        EditorState.readOnly.of(readOnly), EditorView.editable.of(!readOnly),
        isMarkdown ? markdownExtensions() : sourceExtensions(filename, readOnly),
        keymap.of([...defaultKeymap, ...historyKeymap]),
        EditorState.transactionFilter.of(tr => {
            if (!tr.docChanged || (!readOnly && textEncoder.encode(tr.newDoc.toString()).length <= limit)) return tr
            return []
        }),
        EditorView.updateListener.of(update => {
            if (update.docChanged) send({type: 'change', id: current, text: update.state.doc.toString()})
        }),
    ]})
}

window.addEventListener('causality', event => {
    let message
    try { message = JSON.parse(event.detail) } catch { return }
    const {type, id} = message
    if (type === 'copied') {
        const pending = pendingCopies.get(message.request)
        if (pending?.id === id) {
            pendingCopies.delete(message.request)
            clearTimeout(pending.timeout)
            pending.resolve(true)
        }
        return
    }
    if (type === 'image') {
        const key = JSON.stringify([id, message.target, !!message.wiki])
        const entry = images.get(key)
        if (entry?.waiting) {
            const uri = /^data:image\/(?:png|jpeg|gif|webp);base64,/.test(message.uri) ? message.uri : ''
            for (const image of entry.waiting) setImage(image, uri)
            images.set(key, {uri})
        }
        return
    }
    if (type === 'snapshot') return snapshot(id, message.action)
    if (type === 'drop') {
        documents.delete(id)
        for (const key of images.keys()) {
            if (key.startsWith('[' + id + ',')) images.delete(key)
        }
        if (current === id) current = 0
        return
    }
    if (type !== 'open') return
    if (current === id) {
        if (!message.markdown) view.focus()
        return
    }
    if (current) documents.set(current, {state: view.state, scroll: view.scrollDOM.scrollTop})
    const prior = documents.get(id)
    view.contentDOM.blur()
    current = id
    view.setState(prior ? prior.state : openState(message))
    view.scrollDOM.scrollTop = prior?.scroll || 0
    if (!message.markdown) view.focus()
})

send({type: 'ready'})
