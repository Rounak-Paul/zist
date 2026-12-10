import {Compartment, EditorSelection, EditorState, countColumn} from '@codemirror/state'
import {EditorView, highlightActiveLine, highlightActiveLineGutter, keymap, lineNumbers, showPanel} from '@codemirror/view'
import {indentWithTab} from '@codemirror/commands'
import {bracketMatching, foldGutter, foldKeymap, indentOnInput, indentUnit} from '@codemirror/language'
import {closeBrackets, closeBracketsKeymap} from '@codemirror/autocomplete'
import {gotoLine, highlightSelectionMatches, searchKeymap} from '@codemirror/search'
import {fileLanguage} from './code.js'

/** Select a logical line by clicking its number, or extend the selection with Shift. */
function selectNumberedLine(view, block, event) {
    if (event.button !== 0) return false
    const {state} = view
    const line = state.doc.lineAt(block.from)
    const end = Math.min(line.to + 1, state.doc.length)
    const anchor = event.shiftKey ? state.selection.main.anchor : line.from
    const head = anchor > line.from ? line.from : end
    view.dispatch({selection: EditorSelection.single(anchor, head)})
    view.focus()
    return true
}

/** Display the cursor position and provide access to Go to Line and line wrapping. */
function fileStatus(view, wrapping, toggleWrap) {
    const dom = document.createElement('div')
    dom.className = 'source-status'
    const position = document.createElement('button')
    const wrap = document.createElement('button')
    position.type = wrap.type = 'button'
    position.title = 'Go to line'
    wrap.textContent = 'Wrap'
    wrap.title = 'Toggle line wrapping'
    position.addEventListener('click', () => gotoLine(view))
    wrap.addEventListener('click', () => {
        toggleWrap(view)
        view.focus()
    })
    dom.append(wrap, position)
    const update = () => {
        const state = view.state
        const head = state.selection.main.head
        const line = state.doc.lineAt(head)
        const column = countColumn(state.sliceDoc(line.from, head), state.tabSize) + 1
        position.textContent = `Ln ${line.number}, Col ${column}`
        wrap.setAttribute('aria-pressed', String(wrapping.get(state) === EditorView.lineWrapping))
    }
    update()
    return {dom, bottom: true, update}
}

/** Mount the source-file gutter and keep wrapping and navigation state per file. */
export function sourceExtensions(filename, readOnly) {
    const language = fileLanguage(filename)
    const wrapping = new Compartment()
    const toggleWrap = view => {
        const active = wrapping.get(view.state) === EditorView.lineWrapping
        view.dispatch({effects: wrapping.reconfigure(active ? [] : EditorView.lineWrapping)})
        return true
    }
    return [
        EditorView.editorAttributes.of({class: 'zist-source-editor'}),
        wrapping.of(language ? [] : EditorView.lineWrapping),
        lineNumbers({domEventHandlers: {mousedown: selectNumberedLine}}),
        highlightActiveLine(), highlightActiveLineGutter(), highlightSelectionMatches(),
        bracketMatching(),
        showPanel.of(view => fileStatus(view, wrapping, toggleWrap)),
        keymap.of([{key: 'Alt-z', run: toggleWrap}, ...searchKeymap]),
        language ? [language, foldGutter(), keymap.of(foldKeymap)] : [],
        readOnly ? [] : [
            indentUnit.of('    '), EditorState.tabSize.of(4), keymap.of([indentWithTab]),
            language ? [indentOnInput(), closeBrackets(), keymap.of(closeBracketsKeymap)] : [],
        ],
    ]
}
