import {Facet, MapMode, StateEffect, StateField} from '@codemirror/state'
import {BlockWrapper, Decoration, EditorView, WidgetType} from '@codemirror/view'
import {syntaxTree} from '@codemirror/language'
import {codeAtLine} from './blocks.js'

const wrapBlock = StateEffect.define({map: (from, changes) => changes.mapPos(from, 1, MapMode.TrackAfter) ?? undefined})
const copyHandler = Facet.define({combine: values => values[0]})

/** Find the source lines that belong to a code block and its optional fence markers. */
export function codeBounds(node, doc) {
    const first = doc.lineAt(node.from), last = doc.lineAt(Math.max(node.from, node.to - 1))
    const fenced = node.name === 'FencedCode'
    const markers = fenced ? node.node.getChildren('CodeMark') : []
    const closing = markers.length > 1 ? doc.lineAt(markers.at(-1).from) : null
    return {
        first, last, fenced, closing,
        start: first.number + Number(fenced),
        end: closing ? closing.number - 1 : last.number,
    }
}

/** Keep the code controls inside the document flow without changing its source. */
class CodeToolbar extends WidgetType {
    constructor(from, language, wrapped) {
        super()
        this.from = from
        this.language = language
        this.wrapped = wrapped
    }

    eq(other) {
        return this.from === other.from && this.language === other.language && this.wrapped === other.wrapped
    }

    updateDOM(dom, _view, previous) {
        if (previous?.from !== this.from || previous.language !== this.language) return false
        dom.querySelector('button[aria-pressed]').setAttribute('aria-pressed', String(this.wrapped))
        return true
    }

    toDOM(view) {
        const toolbar = document.createElement('div')
        toolbar.className = 'note-code-toolbar'
        const language = document.createElement('span')
        language.className = 'note-code-language'
        language.textContent = this.language
        const wrap = document.createElement('button')
        const copy = document.createElement('button')
        wrap.type = copy.type = 'button'
        wrap.textContent = 'Wrap'
        wrap.title = 'Toggle line wrapping for this block'
        wrap.setAttribute('aria-pressed', String(this.wrapped))
        copy.className = 'note-code-copy'
        copy.textContent = 'Copy'
        copy.title = 'Copy code'
        let reset
        wrap.addEventListener('click', () => {
            view.dispatch({effects: wrapBlock.of(this.from)})
        })
        copy.addEventListener('click', async () => {
            const state = view.state
            const text = codeAtLine(state, state.doc.lineAt(this.from).number)
            copy.disabled = true
            const success = await view.state.facet(copyHandler)(text)
            if (!copy.isConnected) return
            clearTimeout(reset)
            copy.disabled = false
            copy.textContent = success ? 'Copied' : 'Retry'
            reset = setTimeout(() => { copy.textContent = 'Copy' }, 1300)
        })
        toolbar.addEventListener('mousedown', event => {
            if (event.button === 0 && event.target.closest('button')) event.preventDefault()
        })
        toolbar.append(language, wrap, copy)
        return toolbar
    }
}

/** Wrap existing editable lines in a panel and a block-local scroll area. */
function decorateCode(state, wrapped) {
    const {doc} = state
    const wrappers = [], headers = []
    syntaxTree(state).iterate({enter(node) {
        if (node.name !== 'FencedCode' && node.name !== 'CodeBlock') return
        const {first, last, start, end} = codeBounds(node, doc)
        const to = last.to
        if (to <= first.from) return
        const info = node.node.getChild('CodeInfo')
        const name = info ? doc.sliceString(info.from, info.to).trim().split(/\s+/, 1)[0] : ''
        const wrap = wrapped.has(first.from)
        wrappers.push(BlockWrapper.create({
            tagName: 'div', rank: 60,
            attributes: {class: 'note-code-panel', 'data-wrap': String(wrap)},
        }).range(first.from, to))

        if (start <= end) {
            const bodyStart = doc.line(start).from
            const bodyEnd = doc.line(end).to
            if (bodyStart < bodyEnd) wrappers.push(BlockWrapper.create({
                tagName: 'div', rank: 40, attributes: {class: 'note-code-body'},
            }).range(bodyStart, bodyEnd))
        }
        headers.push(Decoration.widget({
            side: -1, widget: new CodeToolbar(first.from, name || 'Plain text', wrap),
        }).range(first.from))
        return false
    }})
    return {wrapped, wrappers: BlockWrapper.set(wrappers, true), headers: Decoration.set(headers, true)}
}

const codeBlocks = StateField.define({
    create(state) { return decorateCode(state, new Set()) },
    update(value, tr) {
        const toggles = tr.effects.filter(effect => effect.is(wrapBlock))
        if (!tr.docChanged && !toggles.length && syntaxTree(tr.state) === syntaxTree(tr.startState)) return value
        const wrapped = new Set()
        for (const from of value.wrapped) {
            const next = tr.changes.mapPos(from, 1, MapMode.TrackAfter)
            if (next != null) wrapped.add(tr.newDoc.lineAt(next).from)
        }
        for (const effect of toggles) {
            if (wrapped.has(effect.value)) wrapped.delete(effect.value)
            else wrapped.add(effect.value)
        }
        return decorateCode(tr.state, wrapped)
    },
    provide: field => [
        EditorView.decorations.from(field, value => value.headers),
        EditorView.blockWrappers.from(field, value => value.wrappers),
    ],
})

/** Scroll the current code viewport when the caret moves past its horizontal edge. */
function revealCodeCaret(update) {
    if (!update.view.hasFocus || (!update.selectionSet && !update.docChanged)) return
    update.view.requestMeasure({
        key: revealCodeCaret,
        read(view) {
            const head = view.state.selection.main.head
            const {node} = view.domAtPos(head)
            const element = node.nodeType === Node.ELEMENT_NODE ? node : node.parentElement
            const body = element?.closest('.note-code-panel[data-wrap=false] .note-code-body')
            if (!body || body.scrollWidth <= body.clientWidth) return null
            const caret = view.coordsAtPos(head)
            if (!caret) return null
            const bounds = body.getBoundingClientRect()
            const delta = caret.left < bounds.left + 8 ? caret.left - bounds.left - 8 :
                Math.max(0, caret.right - bounds.left - body.clientWidth + 8)
            return {body, delta}
        },
        write(result) {
            if (result?.delta) result.body.scrollLeft += result.delta
        },
    })
}

/** Enable native editing, local wrapping, and a clipboard button for each code block. */
export function codeBlocksExtension(copy) {
    return [copyHandler.of(copy), codeBlocks, EditorView.updateListener.of(revealCodeCaret)]
}
