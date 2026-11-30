#!/usr/bin/env python3
"""State and summary page of a release-gate run on AWS (gate.sh).

  summary.py --bucket B --run RUN --state          one line per platform and segment; ALL-DONE when nothing is pending
  summary.py --bucket B --run RUN --html out.html  the summary page: per platform, per segment, pass/fail counts and
                                                   every failing check
Syncs the small files of s3://B/runs/RUN/ with the AWS CLI (no SDK needed).
"""
import argparse, datetime, html, os, subprocess, tempfile

def fetch(bucket, run):
    """The run's small files (plan, assignments, statuses, results, manifests) in a local folder."""
    d = os.path.join(tempfile.gettempdir(), f'raya-gate-{run}')
    subprocess.run(['aws', 's3', 'sync', '--only-show-errors', '--delete', f's3://{bucket}/runs/{run}/', d, '--exclude', '*',
                    '--include', 'plan.txt', '--include', '*/assign/*', '--include', '*/status', '--include', '*/results.tsv',
                    '--include', '*/MANIFEST.txt'], check=False)
    return d

def text(d, rel):
    try:
        with open(os.path.join(d, rel), errors='replace') as f: return f.read()
    except OSError: return None

PLATFORMS = ['macos-arm64', 'macos-x64', 'linux-x64', 'linux-arm64', 'windows-x64']

def load(bucket, run):
    d = fetch(bucket, run)
    plan = dict(l.split('=', 1) for l in (text(d, 'plan.txt') or '').splitlines() if '=' in l)
    plats = {}
    for p in PLATFORMS:
        ad = os.path.join(d, p, 'assign')
        if not os.path.isdir(ad): continue
        segs = []
        for a in sorted(os.listdir(ad)):
            segs += [s for s in (text(ad, a) or '').splitlines() if s.strip()]
        build = (text(d, f'{p}/build/status') or 'PENDING').strip()
        manifest = text(d, f'{p}/build/candidate/MANIFEST.txt') or ''
        rows = []
        for s in segs:
            n = s.replace(' ', '_').replace('/', '_')
            st = (text(d, f'{p}/seg/{n}/status') or 'PENDING').strip()
            res = []
            if st.startswith('DONE'):
                for line in (text(d, f'{p}/seg/{n}/results.tsv') or '').splitlines():
                    f = line.rstrip('\r').split('\t')
                    if len(f) >= 2: res.append((f[0], f[1], f[2] if len(f) > 2 else ''))
            rows.append({'seg': s, 'name': n, 'status': st, 'results': res})
        plats[p] = {'build': build, 'manifest': manifest, 'rows': rows}
    return plan, plats

def done(pl):
    if pl['build'].startswith('FAIL'): return True
    return all(r['status'].startswith('DONE') for r in pl['rows'])

def state(plan, plats):
    out = []
    for p, pl in plats.items():
        n_done = sum(r['status'].startswith('DONE') for r in pl['rows'])
        np_ = sum(x[0] == 'PASS' for r in pl['rows'] for x in r['results'])
        nf = sum(x[0] == 'FAIL' for r in pl['rows'] for x in r['results'])
        ns = sum(x[0] == 'SKIP' for r in pl['rows'] for x in r['results'])
        cur = [r['seg'] for r in pl['rows'] if r['status'].startswith('RUNNING')]
        out.append(f"{p}: build {pl['build'].split(' ')[0]}; segments {n_done}/{len(pl['rows'])} done; checks {np_} pass, {nf} fail, {ns} skipped"
                   + (f"; running: {', '.join(cur)}" if cur else ''))
        for r in pl['rows']:
            for x in r['results']:
                if x[0] in ('FAIL', 'SKIP'): out.append(f"  {x[0]} [{r['seg']}] {x[1]}: {x[2][:300]}")
    if plats and all(done(pl) for pl in plats.values()): out.append('ALL-DONE')
    return '\n'.join(out)

CSS = """
:root{--bg:#fff;--fg:#1d1d1f;--mut:#6e6e73;--line:#e5e5ea;--pass:#1a7f37;--fail:#cf222e;--pend:#9a6700}
@media (prefers-color-scheme: dark){:root{--bg:#111;--fg:#f2f2f7;--mut:#a1a1a6;--line:#2c2c2e;--pass:#3fb950;--fail:#ff6b6b;--pend:#d29922}}
body{background:var(--bg);color:var(--fg);font:14px/1.45 -apple-system,system-ui,sans-serif;margin:0 auto;max-width:1100px;padding:16px}
h1{font-size:22px;margin:8px 0} h2{font-size:17px;margin:28px 0 6px} .mut{color:var(--mut)}
table{border-collapse:collapse;width:100%;margin:6px 0 10px} td,th{border-bottom:1px solid var(--line);padding:5px 6px;text-align:left;vertical-align:top}
th{font-weight:600;color:var(--mut)} .PASS{color:var(--pass);font-weight:600} .FAIL{color:var(--fail);font-weight:600} .PEND{color:var(--pend)} .SKIP{color:var(--mut);font-weight:600}
code,pre{font:12px ui-monospace,Menlo,monospace} pre{white-space:pre-wrap;margin:0} .wrap{overflow-x:auto}
"""

def page(run, plan, plats):
    e = html.escape
    h = [f'<!doctype html><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">'
         f'<title>Raya release gate {e(run)}</title><style>{CSS}</style>',
         f'<h1>Raya release gate on AWS</h1><p class="mut">run {e(run)} · REF {e(plan.get("REF", ""))} = '
         f'<code>{e(plan.get("SHA", ""))}</code> · started {e(plan.get("STARTED", ""))} · generated '
         f'{datetime.datetime.utcnow().strftime("%Y-%m-%dT%H:%M:%SZ")}</p>']
    h.append('<div class="wrap"><table><tr><th>platform</th><th>build</th><th>segments</th><th>checks passed</th><th>checks failed</th><th>skipped (platform)</th></tr>')
    for p, pl in plats.items():
        np_ = sum(x[0] == 'PASS' for r in pl['rows'] for x in r['results'])
        nf = sum(x[0] == 'FAIL' for r in pl['rows'] for x in r['results'])
        ns = sum(x[0] == 'SKIP' for r in pl['rows'] for x in r['results'])
        nd = sum(r['status'].startswith('DONE') for r in pl['rows'])
        b = pl['build'].split(' ')[0]
        h.append(f'<tr><td>{p}</td><td class="{"PASS" if b == "OK" else "FAIL" if b == "FAIL" else "PEND"}">{e(pl["build"])}</td>'
                 f'<td>{nd}/{len(pl["rows"])}</td><td class="PASS">{np_}</td><td class="{"FAIL" if nf else "PASS"}">{nf}</td><td class="SKIP">{ns}</td></tr>')
    h.append('</table></div>')
    for p, pl in plats.items():
        h.append(f'<h2>{p}</h2>')
        if pl['manifest']: h.append(f'<pre class="mut">{e(pl["manifest"].strip())}</pre>')
        h.append('<div class="wrap"><table><tr><th>segment</th><th>pass</th><th>fail</th><th>time</th><th>failing checks / detail</th></tr>')
        for r in pl['rows']:
            np_ = sum(x[0] == 'PASS' for x in r['results']); nf = sum(x[0] == 'FAIL' for x in r['results'])
            t = next((w for w in r['status'].split() if w.endswith('s') and w[:-1].isdigit()), '')
            det = '<br>'.join(f'<b class="{x[0]}">{x[0]}</b> <b>{e(x[1])}</b>: {e(x[2][:700])}' for x in r['results'] if x[0] in ('FAIL', 'SKIP'))
            if not r['results']: det = f'<span class="PEND">{e(r["status"])}</span>'
            elif not det: det = '<span class="mut">' + e('; '.join(x[2] for x in r['results'] if x[2])[:300]) + '</span>'
            h.append(f'<tr><td>{e(r["seg"])}</td><td class="PASS">{np_}</td><td class="{"FAIL" if nf else "mut"}">{nf}</td>'
                     f'<td class="mut">{e(t)}</td><td>{det}</td></tr>')
        h.append('</table></div>')
    h.append(f'<p class="mut">Logs: s3://…/runs/{e(run)}/&lt;platform&gt;/seg/&lt;segment&gt;/logs.tgz · build logs under &lt;platform&gt;/build/. '
             'Not run: the gate\'s optional application-package step (RAYA_MONOREPO, a private repository).</p>')
    return '\n'.join(h)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--bucket', required=True); ap.add_argument('--run', required=True)
    ap.add_argument('--state', action='store_true'); ap.add_argument('--html')
    a = ap.parse_args()
    plan, plats = load(a.bucket, a.run)
    if a.state: print(state(plan, plats))
    if a.html:
        with open(a.html, 'w') as f: f.write(page(a.run, plan, plats))

if __name__ == '__main__':
    main()
