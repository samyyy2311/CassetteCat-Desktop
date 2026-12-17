import QtQuick

// Rebuilding on every change reset the view, flashing and destroying a row mid-drag.
ListModel {
    id: root
    property var entries: []
    property var entryByKey: ({})
    signal rebuilt()

    function keyFor(entry, seen) {
        let base
        if (entry.type === "header") base = "header:" + entry.title
        else if (entry.type === "current") base = "current"
        else base = (entry.queueEditable ? "next:" : "history:") + (entry.filePath || entry.title || "")
        const n = seen[base] || 0
        seen[base] = n + 1
        return base + "#" + n
    }

    // Mirrors row order to avoid reading rows back out.
    property var rowKeys: []

    // Entries are new objects each time, so compare fields.
    function sameEntry(a, b) {
        const fields = Object.keys(b)
        if (fields.length !== Object.keys(a).length) return false
        return fields.every(field => {
            const x = a[field], y = b[field]
            if (x === y) return true
            if (field !== "track" || !x || !y) return false
            const props = Object.keys(y)
            return props.length === Object.keys(x).length && props.every(p => x[p] === y[p])
        })
    }

    function sync() {
        const seen = {}
        const lookup = {}
        let changed = false
        const keys = entries.map(entry => {
            const key = keyFor(entry, seen)
            const previous = entryByKey[key]
            const same = previous !== undefined && sameEntry(previous, entry)
            lookup[key] = same ? previous : entry
            changed = changed || !same
            return key
        })
        // Unchanged queues leave row bindings alone.
        if (changed || keys.length !== rowKeys.length) entryByKey = lookup

        // Planned on a copy; a many-step reorder (a shuffle) is cheaper as a reset.
        const wanted = new Set(keys)
        const rows = rowKeys.slice()
        const steps = []
        for (let i = 0; i < keys.length && steps.length <= 64; ++i) {
            while (i < rows.length && !wanted.has(rows[i])) {
                steps.push({ remove: i })
                rows.splice(i, 1)
            }
            if (rows[i] === keys[i]) continue
            const found = rows.indexOf(keys[i], i + 1)
            if (found >= 0) {
                steps.push({ from: found, to: i })
                rows.splice(i, 0, rows.splice(found, 1)[0])
            } else {
                steps.push({ insert: i, key: keys[i] })
                rows.splice(i, 0, keys[i])
            }
        }

        if (count === 0) {
            append(keys.map(key => ({ key: key })))
            rowKeys = keys
            rebuilt()
            return
        }
        // Rewriting in place keeps delegates and scroll, so a shuffle doesn't flash.
        if (steps.length > 64) {
            for (let i = 0; i < Math.min(count, keys.length); ++i) {
                if (rowKeys[i] !== keys[i]) set(i, { key: keys[i] })
            }
            if (count > keys.length) remove(keys.length, count - keys.length)
            else if (keys.length > count) append(keys.slice(count).map(key => ({ key: key })))
            rowKeys = keys
            return
        }
        for (const step of steps) {
            if (step.remove !== undefined) remove(step.remove, 1)
            else if (step.insert !== undefined) insert(step.insert, { key: step.key })
            else move(step.from, step.to, 1)
        }
        if (count > keys.length) remove(keys.length, count - keys.length)
        rowKeys = keys
    }

    onEntriesChanged: sync()
}
