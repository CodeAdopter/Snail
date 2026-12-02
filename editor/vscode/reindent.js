// Re-indents Snail code pasted into a .snail file. Snail reads blocks from indentation, which may
// only be spaces, so code pasted from elsewhere (another depth, a web page, a file indented with
// tabs) must be moved to the depth of the place it lands. extension.js calls `reindentPaste` from
// its paste edit provider; this file does not use the vscode module, so test/reindent.test.js runs
// it with node alone.
'use strict';

// The lines that start a block, which follows on the lines below them: declarations with bodies,
// headers with a condition or subject, and the words that stand alone.
const Declaration = /^((@\w+(\([^)]*\))?\s+)*(static\s+)?fn\b|(struct|enum|packed|extend)\b)/;
const Header = /^(if|elif|while|for|match|with)\b/;
const Alone = /^(loop|else|defer|init|test\s+".*")$/;

// Returns `line` with each tab in its leading white space replaced by `unit`.
function expandIndent(line, unit) {
    const lead = /^[ \t]*/.exec(line)[0];
    return lead.replace(/\t/g, unit) + line.slice(lead.length);
}

// Returns the number of spaces that start `line`, whose tabs are already expanded.
function indentWidth(line) {
    return /^ */.exec(line)[0].length;
}

// Reads the code of `line`: its text without the comment and the white space around it, the depth
// of the brackets still open at its end, and whether a ':' outside brackets and strings is followed
// by a statement on the same line, as in `if done: return`.
function scan(line) {
    let quote = '';
    let depth = 0;
    let colon = -1;
    let end = line.length;
    for (let i = 0; i < line.length; i++) {
        const c = line[i];
        if (quote) {
            if (c === '\\') i++;
            else if (c === quote) quote = '';
        } else if (c === '"' || c === "'") {
            quote = c;
        } else if (c === '#') {
            end = i;
            break;
        } else if (c === '(' || c === '[') {
            depth++;
        } else if (c === ')' || c === ']') {
            depth = Math.max(depth - 1, 0);
        } else if (c === ':' && depth === 0 && colon < 0) {
            colon = i;
        }
    }
    const code = line.slice(0, end).trim();
    const inline = colon >= 0 && line.slice(colon + 1, end).trim().length > 0;
    return { code, depth, inline };
}

// Returns true if the lines below `line` are indented deeper as part of it: it starts a block, or a
// bracket it opens is still open at its end, so the line after it continues it.
function opensIndent(line) {
    const { code, depth, inline } = scan(line);
    if (code.length === 0) return false;
    if (depth > 0) return true;
    if (inline) return false;
    return Declaration.test(code) || Header.test(code) || Alone.test(code);
}

// Returns the text to insert for `text` pasted at a cursor, re-indented, or undefined if a paste of
// it needs no change, as one line needs none.
//
// - `prefix` is the text before the cursor on its line, and `suffix` the text after it.
// - `above` is the nearest line above the cursor's that holds code, or undefined.
// - `copiedIndent` is the white space before where the copied text started on its line, when the
//   copy was made from a Snail file in the editor, so the first line's depth is known. Without it,
//   a first line that starts at column 0 while the others are indented was copied from the middle
//   of its line: its depth is taken to be one unit less than theirs if it starts a block or opens
//   a bracket, and theirs otherwise.
// - `unit` is one level of indentation, four spaces in Snail. `eol` is the document's line break.
//
// The pasted lines lose their tabs and the depth they share, and keep their nesting relative to the
// first line, which goes at the cursor's depth. That depth is the cursor's column when only white
// space is before it, and the depth of its line when code is. At column 0 it is the depth of the
// code after the cursor on its line, or else that of the line above, one unit deeper when that line
// starts a block. Blank lines are left empty.
function reindentPaste(text, { prefix = '', suffix = '', above, copiedIndent, unit = '    ', eol = '\n' } = {}) {
    const lines = text.split(/\r\n|\r|\n/).map((line) => expandIndent(line, unit));
    if (lines.length < 2) return undefined;
    const rest = lines.slice(1).filter((line) => line.trim().length > 0);

    let first = indentWidth(lines[0]);
    if (copiedIndent !== undefined) {
        first += indentWidth(expandIndent(copiedIndent, unit));
    } else if (first === 0 && rest.length > 0) {
        const least = Math.min(...rest.map(indentWidth));
        if (least > 0) first = opensIndent(lines[0]) ? Math.max(least - unit.length, 0) : least;
    }

    let anchor = 0;     // the depth the first line takes
    let pad = 0;        // the spaces the first line needs before it, after `prefix`
    if (/\S/.test(prefix)) {
        anchor = indentWidth(expandIndent(prefix, unit));
    } else if (prefix.length > 0) {
        anchor = expandIndent(prefix, unit).length;
    } else if (/\S/.test(suffix)) {
        anchor = indentWidth(expandIndent(suffix, unit));
        pad = anchor;
    } else if (above !== undefined) {
        const line = expandIndent(above, unit);
        anchor = indentWidth(line) + (opensIndent(line) ? unit.length : 0);
        pad = anchor;
    }

    const out = [' '.repeat(pad) + lines[0].trimStart()];
    for (let i = 1; i < lines.length; i++) {
        const line = lines[i];
        if (line.trim().length === 0) {
            out.push('');
            continue;
        }
        out.push(' '.repeat(Math.max(anchor + indentWidth(line) - first, 0)) + line.trimStart());
    }
    const result = out.join(eol);
    return result === text ? undefined : result;
}

module.exports = { reindentPaste, opensIndent };
