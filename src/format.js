.pragma library

// Number formatting and band edits shared by the components. Everything that
// reaches the screen takes the locale as an argument, so a binding re-renders
// when the language changes.

// x with at most maxDec decimals, trailing zeros dropped, in the locale's format.
function num(x, maxDec, loc) {
    var r = Number(x.toFixed(maxDec))
    var d = maxDec
    for (var i = 0; i <= maxDec; ++i) {
        var s = r * Math.pow(10, i)
        if (Math.abs(s - Math.round(s)) < 1e-9) { d = i; break }
    }
    return r.toLocaleString(loc, 'f', d)
}

function freq(f, loc) {
    if (f >= 1000) {
        var k = f / 1000
        return num(k, k >= 10 ? 1 : 2, loc) + " kHz"
    }
    return num(f, f >= 100 ? 0 : 1, loc) + " Hz"
}

// "+2.0 dB"
function gain(g, loc, unit) {
    var r = Math.round(g * 10) / 10
    var s = (r > 0 ? "+" : "") + r.toLocaleString(loc, 'f', 1)
    return unit === false ? s : s + " dB"
}

function q(v, loc) {
    return v.toLocaleString(loc, 'f', 2)
}

// The first number in a text typed by the user, with a trailing k as kilo.
function parse(text, loc) {
    var t = String(text).trim().toLowerCase().replace(/\s+/g, "").replace(",", ".")
    var m = t.match(/^([+\-−]?[0-9]*\.?[0-9]+)(k?)/)
    if (!m) return NaN
    var v = parseFloat(m[1].replace("−", "-"))
    return m[2] === "k" ? v * 1000 : v
}

function clamp(v, lo, hi) { return Math.max(lo, Math.min(hi, v)) }

// Whether a filter type has a gain (shelves and peaking do).
function usesGain(filter) { return filter === 1 || filter === 0x40 || filter === 0x80 }

// Changes some fields of one band and sends it, leaving the others as they are.
function setBand(backend, index, c) {
    var b = backend.bands[index]
    if (!b) return
    var lim = backend.peqLimits
    var f = "frequency" in c ? c.frequency : b.frequency
    var g = "gain" in c ? c.gain : b.gain
    var qq = "q" in c ? c.q : b.q
    f = clamp(f, lim.frequencyMin, lim.frequencyMax)
    g = clamp(g, lim.gainMin, lim.gainMax)
    qq = clamp(qq, lim.qMin, lim.qMax)
    backend.setBand(index, f, g, qq,
                    "filter" in c ? c.filter : b.filter,
                    "enabled" in c ? c.enabled : b.enabled)
}
