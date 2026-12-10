import {gunzipSync, strFromU8} from 'fflate'

// Keep the HTML small enough for WebView2's local-document size limit.
const packed = document.getElementById('note-editor-bundle').textContent
const bytes = Uint8Array.from(atob(packed), character => character.charCodeAt(0))
const script = document.createElement('script')
script.nonce = document.currentScript.nonce
script.textContent = strFromU8(gunzipSync(bytes))
document.head.append(script)
