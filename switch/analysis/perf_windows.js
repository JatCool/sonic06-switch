// Compares runs by how much they draw, from the perf:/phases: lines (5-second windows with physics).
// node perf_windows.js run48 run49 ...   (reads out/logs/<run>/stderr.txt)
const fs = require('fs'), average = (rows, key) => (rows.reduce((sum, row) => sum + row[key], 0) / rows.length).toFixed(1);
for (const run of process.argv.slice(2)) {
    const lines = fs.readFileSync(`out/logs/${run}/stderr.txt`, 'utf8').split('\n'), rows = [];
    lines.forEach((line, i) => {
        const m = /^perf: ([\d.]+) fps; cpu (\d+) gpu (\d+).*?main ([\d.]+) \(of it waiting on game jobs ([\d.]+).*?physics ([\d.]+) ms/.exec(line);
        const draws = /draws (\d+)/.exec(lines[i + 1] ?? '');
        if (m && draws) rows.push({ fps: +m[1], own: m[4] - m[5], wait: +m[5], physics: +m[6], draws: +draws[1] });
    });
    console.log(run, `${rows.length} windows`);
    for (const [from, to] of [[0, 400], [400, 600], [600, 800], [800, 1100], [1100, 1400], [1400, 9999]]) {
        const group = rows.filter(row => row.draws >= from && row.draws < to);
        if (group.length) console.log(`  draws ${from}-${to}: ${group.length} windows, fps ${average(group, 'fps')} (worst ${Math.min(...group.map(row => row.fps))}), main own ${average(group, 'own')} ms, waiting ${average(group, 'wait')} ms, physics ${average(group, 'physics')} ms`);
    }
}
