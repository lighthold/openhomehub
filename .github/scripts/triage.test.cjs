// Tests of the contribution checks in triage.cjs, with fake payloads and a fake GitHub client.
//   node --test .github/scripts/triage.test.cjs
'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const triage = require('./triage.cjs');

const template = fs.readFileSync(path.join(__dirname, '..', 'pull_request_template.md'), 'utf8');

// The template as a contributor fills it in: boxes ticked, own words, an issue when asked for.
function filled({ issue = 'Closes #12', type = 'Bug fix', ticks = true, what, verify } = {}) {
  let body = template
    .replace('Closes #\n', `${issue}\n`)
    .replace(`- [ ] ${type}`, `- [x] ${type}`)
    .replace(
      /(### What does this PR do\?\n\n<!--[\s\S]*?-->\n)/,
      `$1${what ?? 'The relay dropped the agent session when a device reconnected within a second; it now keeps it.'}\n`,
    )
    .replace(
      /(### How did you verify your code works\?\n\n<!--[\s\S]*?-->\n)/,
      `$1${verify ?? 'npm run check && npm test, and ten reconnects on an Orb.'}\n`,
    );
  if (ticks) body = body.replace(/(### Checklist[\s\S]*)/, (m) => m.replaceAll('- [ ]', '- [x]'));
  return body;
}

test('the untouched template fails every content check', () => {
  const r = triage.checkPullRequest({ title: 'fix(relay): keep the session', body: template });
  assert.equal(r.type, 'fix');
  assert.equal(r.needsIssue, true, '"Closes #" without a number is no reference');
  const text = r.problems.join('\n');
  for (const part of ['Type of change', 'What does this PR do?', 'How did you verify', 'Checklist', 'existing issue']) {
    assert.match(text, new RegExp(part.replace('?', '\\?')));
  }
});

test('a filled-in fix with a linked issue passes', () => {
  const r = triage.checkPullRequest({ title: 'fix(relay): keep the session after a reconnect', body: filled() });
  assert.deepEqual(r.problems, []);
  assert.deepEqual(r.notes, []);
});

test('titles', () => {
  const ok = [
    'fix: short',
    'feat(firmware): add a timer face',
    'docs(case): print settings for the Cube',
    'chore(ci)!: drop Node 22',
    'refactor(orb-mini): split the display init',
    'test(relay): cover the OTA size check',
  ];
  const bad = [
    'Fix the relay',
    'fix(relay):missing space',
    'feature(relay): wrong type',
    'fix(relay,firmware): two scopes',
    'Fix(relay): capital type',
    'perf: not a type here',
    'fix (relay): space before the scope',
    '',
  ];
  for (const title of ok) assert.ok(triage.checkPullRequest({ title, body: filled() }).type, title);
  for (const title of bad) {
    const r = triage.checkPullRequest({ title, body: filled() });
    assert.equal(r.type, null, title);
    assert.match(r.problems[0], /type\(scope\): summary/, title);
  }
});

test('fix, chore and test need an issue; feat, docs and refactor do not', () => {
  for (const type of ['fix', 'chore', 'test']) {
    const r = triage.checkPullRequest({ title: `${type}: x y`, body: filled({ issue: 'Closes #' }) });
    assert.equal(r.needsIssue, true, type);
  }
  for (const type of ['feat', 'docs', 'refactor']) {
    const r = triage.checkPullRequest({ title: `${type}: x y`, body: filled({ issue: 'Closes #' }) });
    assert.equal(r.needsIssue, false, type);
    assert.deepEqual(r.problems, [], type);
  }
});

test('issue references', () => {
  const title = 'fix(relay): x';
  for (const issue of ['Closes #12', 'Fixes #7', 'resolves #3', 'See #45', 'https://github.com/lighthold/openhomehub/issues/9']) {
    assert.equal(triage.checkPullRequest({ title, body: filled({ issue }) }).needsIssue, false, issue);
  }
  for (const issue of ['Closes #', 'none', 'Closes &#35;12', '<!-- Closes #12 -->']) {
    assert.equal(triage.checkPullRequest({ title, body: filled({ issue }) }).needsIssue, true, issue);
  }
  // A sidebar "Development" link counts even with nothing in the description.
  assert.equal(triage.checkPullRequest({ title, body: filled({ issue: '' }), linkedIssues: 1 }).needsIssue, false);
});

test('missing sections, unticked boxes and placeholder-only text are reported', () => {
  const r1 = triage.checkPullRequest({ title: 'fix: x', body: 'Fixed it. Closes #4' });
  assert.match(r1.problems.join('\n'), /missing these sections/);
  const r2 = triage.checkPullRequest({ title: 'docs: x', body: filled({ ticks: false }) });
  assert.match(r2.problems.join('\n'), /Tick every box under "Checklist" \(5 open\)/);
  const r3 = triage.checkPullRequest({ title: 'docs: x', body: filled({ what: 'fix' }) });
  assert.match(r3.problems.join('\n'), /What does this PR do\?/);
  const r4 = triage.checkPullRequest({ title: 'docs: x', body: filled({ type: 'Nothing like this' }) });
  assert.match(r4.problems.join('\n'), /Type of change/);
  assert.equal(triage.checkPullRequest({ title: 'docs: x', body: null }).problems.length, 1);
  assert.equal(triage.checkPullRequest({ title: 'fix: x', body: null }).problems.length, 2);
});

test('a wall of text is a note, not a problem; logs in code blocks do not count', () => {
  const wall = 'This comprehensive change meticulously enhances robustness. '.repeat(80);
  const r = triage.checkPullRequest({ title: 'docs: x', body: filled({ what: wall }) });
  assert.deepEqual(r.problems, []);
  assert.equal(r.notes.length, 1);
  const log = '```\n' + 'E (1234) relay: reconnect\n'.repeat(400) + '```';
  assert.deepEqual(triage.checkPullRequest({ title: 'docs: x', body: filled({ verify: `Serial log:\n${log}` }) }).notes, []);
});

// GitHub renders an issue form as `### Label` sections; empty optional fields read `_No response_`.
const bugIssue = (what, steps = '1. Say the wake word\n2. Ask for the time') =>
  `### Area\n\nRelay\n\n### Board\n\nOrb (ESP32-P4 3.4C)\n\n### Firmware version or commit\n\n_No response_\n\n` +
  `### What happened, and what did you expect?\n\n${what}\n\n### Steps to reproduce\n\n${steps}\n\n` +
  '### Serial log or relay log (redacted)\n\n```text\nE (1) x\n```\n';

test('issues', () => {
  assert.deepEqual(triage.checkIssue({ body: bugIssue('No answer after the wake word; expected the time.') }).problems, []);
  assert.match(triage.checkIssue({ body: bugIssue('_No response_') }).problems[0], /What happened/);
  assert.match(triage.checkIssue({ body: 'it does not work' }).problems[0], /not opened from one of our templates/);
  assert.match(triage.checkIssue({ body: null }).problems[0], /templates/);
  const feature = "### What do you want to do that you can't today?\n\nSet two timers.\n\n### How would you like it to work?\n\nSay both.\n";
  assert.deepEqual(triage.checkIssue({ body: feature }), { problems: [], notes: [] });
  const wall = triage.checkIssue({ body: bugIssue('Overview of the issue. '.repeat(300)) });
  assert.deepEqual(wall.problems, []);
  assert.equal(wall.notes.length, 1);
});

test('exemptions and TEAM_MEMBERS', () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'triage-'));
  const file = path.join(dir, 'TEAM_MEMBERS');
  fs.writeFileSync(file, '# maintainers\nSomeMaintainer\n\n  other-one  # a note\n');
  const team = triage.readTeam(file);
  assert.deepEqual([...team], ['somemaintainer', 'other-one']);
  assert.equal(triage.readTeam(path.join(dir, 'missing')).size, 0);
  assert.equal(triage.readTeam(path.join(__dirname, '..', 'TEAM_MEMBERS')).size, 0, 'the committed file lists nobody');
  assert.ok(triage.isExempt({ login: 'somemaintainer' }, 'CONTRIBUTOR', team));
  assert.ok(triage.isExempt({ login: 'dependabot[bot]', type: 'Bot' }, 'NONE', team));
  assert.ok(triage.isExempt({ login: 'x' }, 'OWNER', team));
  assert.ok(triage.isExempt({ login: 'x' }, 'COLLABORATOR', team));
  assert.ok(!triage.isExempt({ login: 'x' }, 'FIRST_TIME_CONTRIBUTOR', team));
  assert.ok(!triage.isExempt({ login: 'x' }, 'NONE', team));
});

// A fake of the parts of github-script's `github` the handlers use, recording every write.
function fakeGitHub({ comments = [], linked = 0 } = {}) {
  const calls = [];
  const rest = {
    issues: {
      listComments: 'listComments',
      addLabels: async (a) => calls.push(['addLabels', a.issue_number, a.labels]),
      removeLabel: async (a) => calls.push(['removeLabel', a.issue_number, a.name]),
      createComment: async (a) => calls.push(['createComment', a.issue_number, a.body]),
      updateComment: async (a) => calls.push(['updateComment', a.comment_id, a.body]),
    },
  };
  return {
    calls,
    rest,
    paginate: async (fn) => (fn === 'listComments' ? comments : []),
    graphql: async () => {
      calls.push(['graphql']);
      return { repository: { pullRequest: { closingIssuesReferences: { totalCount: linked } } } };
    },
  };
}
const core = { info() {} };
const repo = { owner: 'lighthold', repo: 'openhomehub' };
const prEvent = (pr) => ({
  repo,
  payload: {
    pull_request: { number: 5, draft: false, labels: [], user: { login: 'someone', type: 'User' }, author_association: 'FIRST_TIME_CONTRIBUTOR', ...pr },
  },
});

test('handler: a bad pull request gets labels and one comment', async () => {
  const gh = fakeGitHub();
  await triage.pullRequest({ github: gh, context: prEvent({ title: 'Fixed stuff', body: 'x' }), core });
  assert.deepEqual(gh.calls.map((c) => c[0]), ['addLabels', 'createComment']);
  assert.deepEqual(gh.calls[0], ['addLabels', 5, ['needs-template']]);
  assert.ok(gh.calls[1][2].startsWith(triage.MARKER));
});

test('handler: a fix without an issue asks GitHub for linked issues, then labels needs-issue', async () => {
  const gh = fakeGitHub();
  await triage.pullRequest({ github: gh, context: prEvent({ title: 'fix: x', body: filled({ issue: 'Closes #' }) }), core });
  assert.deepEqual(gh.calls.map((c) => c.slice(0, 1)[0]), ['graphql', 'addLabels', 'createComment']);
  assert.deepEqual(gh.calls[1], ['addLabels', 5, ['needs-issue']]);

  const linked = fakeGitHub({ linked: 1 });
  await triage.pullRequest({ github: linked, context: prEvent({ title: 'fix: x', body: filled({ issue: 'Closes #' }) }), core });
  assert.deepEqual(linked.calls.map((c) => c[0]), ['graphql'], 'a sidebar link satisfies the check; nothing posted');
});

test('handler: fixing the pull request removes labels and updates the comment', async () => {
  const gh = fakeGitHub({ comments: [{ id: 99, user: { type: 'Bot' }, body: `${triage.MARKER}\nold` }] });
  const labels = [{ name: 'needs-template' }, { name: 'needs-issue' }, { name: 'bug' }];
  await triage.pullRequest({ github: gh, context: prEvent({ title: 'fix(relay): x', body: filled(), labels }), core });
  assert.deepEqual(gh.calls.map((c) => c.slice(0, 3)), [
    ['removeLabel', 5, 'needs-template'],
    ['removeLabel', 5, 'needs-issue'],
    ['updateComment', 99, gh.calls[2][2]],
  ]);
  assert.match(gh.calls[2][2], /now follows the/);
});

test('handler: a clean first run, a draft and a team member post nothing', async () => {
  for (const pr of [
    { title: 'fix(relay): x', body: filled() },
    { title: 'bad', body: '', draft: true },
    { title: 'bad', body: '', author_association: 'MEMBER' },
    { title: 'Bump vitest from 5.1.0 to 5.1.1', body: '', user: { login: 'dependabot[bot]', type: 'Bot' } },
  ]) {
    const gh = fakeGitHub();
    await triage.pullRequest({ github: gh, context: prEvent(pr), core });
    assert.deepEqual(gh.calls, [], JSON.stringify(pr));
  }
});

test('handler: a comment by someone else quoting the marker is not edited', async () => {
  const gh = fakeGitHub({ comments: [{ id: 1, user: { type: 'User' }, body: `quote ${triage.MARKER}` }] });
  await triage.pullRequest({ github: gh, context: prEvent({ title: 'bad', body: '' }), core });
  assert.deepEqual(gh.calls.map((c) => c[0]), ['addLabels', 'createComment']);
});

test('handler: issues', async () => {
  const context = (body, extra = {}) => ({
    repo,
    payload: { issue: { number: 8, labels: [], user: { login: 'someone', type: 'User' }, author_association: 'NONE', body, ...extra } },
  });
  const bad = fakeGitHub();
  await triage.issue({ github: bad, context: context('help'), core });
  assert.deepEqual(bad.calls.map((c) => c[0]), ['addLabels', 'createComment']);
  const good = fakeGitHub();
  await triage.issue({ github: good, context: context(bugIssue('No answer after the wake word.')), core });
  assert.deepEqual(good.calls, []);
  const owner = fakeGitHub();
  await triage.issue({ github: owner, context: context('note to self', { author_association: 'OWNER' }), core });
  assert.deepEqual(owner.calls, []);
});
