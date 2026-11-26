# Genesis for VS Code

Syntax highlighting for Genesis files (`.gen`): comments, strings, numbers, the special forms, and the
functions of the core and of the standard library.

To install it, copy this folder into the extensions folder of VS Code and restart the editor:

```sh
cp -r editors/vscode ~/.vscode/extensions/genesis-language
```

The lists of names in `syntaxes/genesis.tmLanguage.json` were taken from the interpreter's tables. When a
function is added or renamed, add or change its name there.
