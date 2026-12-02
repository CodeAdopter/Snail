// Tests reindent.js, the re-indentation of Snail code pasted into a .snail file, with node alone:
//
//     node editor/vscode/test/reindent.test.js
//
// tools/test runs it when node is on PATH. Each case pastes `text` at a cursor described by the
// options and expects the text inserted, or undefined for a paste left as it is.
'use strict';

const assert = require('assert');
const path = require('path');
const { reindentPaste, opensIndent } = require(path.join(__dirname, '..', 'reindent.js'));

const cases = [
    {
        name: 'a block copied with its indentation, pasted at a deeper cursor',
        text: '        if x\n            y()\n        z()',
        options: { prefix: '            ', copiedIndent: '' },
        want: 'if x\n                y()\n            z()',
    },
    {
        name: 'the copied line started after its indentation, which the copy recorded',
        text: 'while a\n            b()\n        c()',
        options: { prefix: '    ', copiedIndent: '        ' },
        want: 'while a\n        b()\n    c()',
    },
    {
        name: 'tabs become four spaces',
        text: 'if x\n\ty()\n\t\tz()',
        options: { prefix: '    ' },
        want: 'if x\n        y()\n            z()',
    },
    {
        name: 'a first line copied from the middle of a statement list keeps the depth of the others',
        text: 'x = 1\n        y = 2\n        if y\n            z()',
        options: { prefix: '    ' },
        want: 'x = 1\n    y = 2\n    if y\n        z()',
    },
    {
        name: 'a first line copied from the middle of a header sits one unit above its body',
        text: 'for i in 0..n\n            total += i',
        options: { prefix: '    ' },
        want: 'for i in 0..n\n        total += i',
    },
    {
        name: 'pasted after code, lines continue from the depth of the cursor line',
        text: 'add(\n    1,\n    2)',
        options: { prefix: '    let k = ' },
        want: 'add(\n        1,\n        2)',
    },
    {
        name: 'whole lines at column 0 take the depth of the code after the cursor',
        text: '        a()\n        b()\n',
        options: { prefix: '', suffix: '    run()', copiedIndent: '' },
        want: '    a()\n    b()\n',
    },
    {
        name: 'at column 0 of a blank line, one unit below a line that starts a block',
        text: 'a()\nb()',
        options: { prefix: '', above: 'fn main()', copiedIndent: '' },
        want: '    a()\n    b()',
    },
    {
        name: 'at column 0 of a blank line, the depth of the line above',
        text: '    a()\n    b()',
        options: { prefix: '', above: '        x = 1', copiedIndent: '' },
        want: '        a()\n        b()',
    },
    {
        name: 'blank lines are left empty',
        text: 'if a\n        \n    b()',
        options: { prefix: '    ' },
        want: 'if a\n\n        b()',
    },
    {
        name: 'lines shallower than the first stop at column 0',
        text: '    x()\ny()',
        options: { prefix: '', copiedIndent: '' },
        want: 'x()\ny()',
    },
    {
        name: 'CRLF documents get CRLF line breaks',
        text: 'if a\n    b()',
        options: { prefix: '    ', eol: '\r\n', copiedIndent: '' },
        want: 'if a\r\n        b()',
    },
    {
        name: 'CRLF line breaks in the text are read',
        text: '    if a\r\n        b()',
        options: { prefix: '        ', eol: '\r\n', copiedIndent: '' },
        want: 'if a\r\n            b()',
    },
    {
        name: 'one line is pasted as it is',
        text: '    win.dt',
        options: { prefix: '        ' },
        want: undefined,
    },
    {
        name: 'text already at its place is pasted as it is',
        text: 'a()\n    b()',
        options: { prefix: '    ' },
        want: undefined,
    },
];

const opens = [
    ['fn area(w: f32, h: f32) -> f32', true],
    ['@inline fn f()', true],
    ['struct Vec2', true],
    ['    while win.frame()', true],
    ['if done: return', false],
    ['else', true],
    ['defer', true],
    ['defer list.free()', false],
    ['print(a,', true],
    ['x = 1  # if', false],
    ['extern fn g(x: int)', false],
];

let failed = 0;
for (const c of cases) {
    try {
        assert.strictEqual(reindentPaste(c.text, c.options), c.want);
        console.log(`ok    ${c.name}`);
    } catch (e) {
        failed++;
        console.log(`FAIL  ${c.name}\n      ${e.message.split('\n').join('\n      ')}`);
    }
}
for (const [line, want] of opens) {
    if (opensIndent(line) !== want) {
        failed++;
        console.log(`FAIL  opensIndent(${JSON.stringify(line)}) should be ${want}`);
    }
}
console.log(failed === 0 ? 'all passed' : `${failed} failed`);
process.exit(failed === 0 ? 0 : 1);
