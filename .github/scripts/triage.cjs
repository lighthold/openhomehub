// Contribution checks for OpenHomeHub pull requests and issues, run by .github/workflows/pr-standards.yml and
// issue-check.yml through actions/github-script. The checks follow CONTRIBUTING.md and the pull request template:
// they label and leave one comment that is updated in place; they never close anything and never fail the job.
//
// Pull request runs use pull_request_target, so this file always comes from the base branch, never from the pull
// request: it reads only the event payload and the GitHub API, and runs no code from the contribution.
//
// The pure check functions are tested in triage.test.cjs:  node --test .github/scripts/triage.test.cjs
'use strict';

const fs = require('node:fs');
const path = require('node:path');

// Conventional titles: `type(scope): summary`, one optional scope, an optional `!` for a breaking change.
const TITLE = /^(feat|fix|docs|chore|refactor|test)(\([A-Za-z0-9-]+\))?!?: \S/;
// Pull request types that must reference an existing issue; feat, docs and refactor are exempt.
const NEEDS_ISSUE = new Set(['fix', 'chore', 'test']);
const PR_SECTIONS = [
  'Issue for this PR',
  'Type of change',
  'What does this PR do?',
  'How did you verify your code works?',
  'Checklist',
];
// Headings of the issue forms in .github/ISSUE_TEMPLATE; the first one identifies the form.
const ISSUE_FORMS = {
  bug: ['What happened, and what did you expect?', 'Steps to reproduce'],
  feature: ["What do you want to do that you can't today?", 'How would you like it to work?'],
};
// Repository owners, organisation members and collaborators are never checked; nor are bots.
const EXEMPT_ASSOCIATIONS = new Set(['OWNER', 'MEMBER', 'COLLABORATOR']);
// Characters of prose (outside code blocks and template comments) above which a description reads as a wall of
// text. Logs belong in code blocks and do not count.
const WALL_OF_TEXT = 4000;
const LABEL = { template: 'needs-template', issue: 'needs-issue' };
const MARKER = '<!-- openhomehub-triage -->';
const GUIDE = 'CONTRIBUTING.md';

const stripComments = (text) => text.replace(/<!--[\s\S]*?-->/g, '');
const prose = (text) => stripComments(text).replace(/```[\s\S]*?(```|$)/g, '').trim();

// `### Heading` (or `##`) -> the text up to the next heading.
function sections(body) {
  const found = new Map();
  let current = null;
  for (const line of body.split(/\r?\n/)) {
    const heading = line.match(/^#{2,3}\s+(.+?)\s*$/);
    if (heading) {
      current = heading[1];
      found.set(current, '');
    } else if (current !== null) {
      found.set(current, found.get(current) + line + '\n');
    }
  }
  return found;
}

const isEmpty = (text) => {
  const t = stripComments(text ?? '').trim();
  return t === '' || t === '_No response_';
};

const hasIssueRef = (text) =>
  /(^|[^\w&])#\d+\b/.test(text) || /github\.com\/[\w.-]+\/[\w.-]+\/issues\/\d+/.test(text);

function readTeam(file) {
  if (!fs.existsSync(file)) return new Set();
  return new Set(
    fs.readFileSync(file, 'utf8')
      .split('\n')
      .map((line) => line.replace(/#.*/, '').trim().toLowerCase())
      .filter(Boolean),
  );
}

function isExempt(user, association, team) {
  const login = (user?.login ?? '').toLowerCase();
  return user?.type === 'Bot' || login.endsWith('[bot]') || EXEMPT_ASSOCIATIONS.has(association) || team.has(login);
}

// title, body: the pull request's; linkedIssues: closing issue references GitHub knows of (the sidebar's
// "Development" links included). Returns { type, problems, notes, needsIssue }.
function checkPullRequest({ title, body, linkedIssues = 0 }) {
  const text = body ?? '';
  const problems = [];
  const notes = [];
  const titleMatch = (title ?? '').match(TITLE);
  const type = titleMatch ? titleMatch[1] : null;
  if (!type) {
    problems.push(
      'The title should follow `type(scope): summary`, with type `feat`, `fix`, `docs`, `chore`, `refactor` or ' +
        '`test` and an optional scope such as `relay`, `firmware` or `case`, for example `fix(relay): keep the ' +
        'session after a reconnect`.',
    );
  }

  const found = sections(text);
  const missing = PR_SECTIONS.filter((name) => !found.has(name));
  if (missing.length > 0) {
    problems.push(
      `The description is missing these sections of the pull request template: ${missing.map((m) => `"${m}"`).join(', ')}.`,
    );
  }
  if (found.has('Type of change') && !/^\s*[-*] \[[xX]\]/m.test(found.get('Type of change'))) {
    problems.push('Tick at least one box under "Type of change".');
  }
  const what = stripComments(found.get('What does this PR do?') ?? '').replace(/\s+/g, ' ').trim();
  if (found.has('What does this PR do?') && what.length < 20) {
    problems.push('Describe under "What does this PR do?", in your own words, what you changed and why.');
  }
  if (found.has('How did you verify your code works?') && isEmpty(found.get('How did you verify your code works?'))) {
    problems.push('Say under "How did you verify your code works?" which checks you ran and what you tried.');
  }
  if (found.has('Checklist')) {
    const open = (found.get('Checklist').match(/^\s*[-*] \[ \]/gm) ?? []).length;
    if (open > 0) {
      problems.push(
        `Tick every box under "Checklist" (${open} open); each item says when it does not apply, so it can be ` +
          'ticked truthfully.',
      );
    }
  }

  const issueSection = found.get('Issue for this PR') ?? text;
  const needsIssue = NEEDS_ISSUE.has(type) && linkedIssues === 0 && !hasIssueRef(stripComments(issueSection));
  if (needsIssue) {
    problems.push(
      `\`${type}\` pull requests must reference an existing issue: add \`Closes #<number>\` under "Issue for this ` +
        'PR". If there is no issue yet, open one from a template first.',
    );
  }

  if (prose(text).length > WALL_OF_TEXT) {
    notes.push(
      'The description is very long. Please cut it down to a short explanation in your own words; large, clearly ' +
        'AI-generated descriptions may be ignored. Logs belong in a code block.',
    );
  }
  return { type, problems, notes, needsIssue };
}

// Issues opened from a form in .github/ISSUE_TEMPLATE carry its headings; one opened another way does not.
function checkIssue({ body }) {
  const text = body ?? '';
  const problems = [];
  const notes = [];
  const found = sections(text);
  const form = Object.entries(ISSUE_FORMS).find(([, headings]) => found.has(headings[0]));
  if (!form) {
    problems.push(
      'This issue was not opened from one of our templates. Please open a new one with the bug report or feature ' +
        'request form; questions and ideas for discussion go to GitHub Discussions.',
    );
  } else {
    const empty = form[1].filter((name) => !found.has(name) || isEmpty(found.get(name)));
    if (empty.length > 0) {
      problems.push(`Please fill in ${empty.map((e) => `"${e}"`).join(' and ')}.`);
    }
  }
  if (prose(text).length > WALL_OF_TEXT) {
    notes.push(
      'This issue is very long. Please keep it to what you saw and how to reproduce it, in your own words; pasted ' +
        'AI-generated summaries may be ignored. Logs belong in the log field or a code block.',
    );
  }
  return { problems, notes };
}

function commentBody(kind, result) {
  if (result.problems.length === 0 && result.notes.length === 0) {
    return `${MARKER}\nThanks, this ${kind} now follows the [contributing guide](../blob/main/${GUIDE}).`;
  }
  const lines = [MARKER, `Thanks for the ${kind}! A few things to sort out, following the [contributing guide](../blob/main/${GUIDE}):`, ''];
  for (const item of [...result.problems, ...result.notes]) lines.push(`- ${item}`);
  lines.push(
    '',
    `Edit the ${kind === 'pull request' ? 'title or description' : 'issue'} and this comment updates itself. ` +
      'If you think the check is wrong, say so here and a maintainer will look.',
  );
  return lines.join('\n');
}

async function syncLabels(github, context, number, current, wanted) {
  const have = new Set(current.map((label) => label.name));
  for (const [name, on] of Object.entries(wanted)) {
    if (on && !have.has(name)) {
      await github.rest.issues.addLabels({ ...context.repo, issue_number: number, labels: [name] });
    } else if (!on && have.has(name)) {
      await github.rest.issues.removeLabel({ ...context.repo, issue_number: number, name });
    }
  }
}

// One comment per pull request or issue, found by its marker and updated in place. A clean first run posts nothing.
async function upsertComment(github, context, number, body, clean) {
  const comments = await github.paginate(github.rest.issues.listComments, {
    ...context.repo,
    issue_number: number,
    per_page: 100,
  });
  const existing = comments.find((c) => c.user?.type === 'Bot' && (c.body ?? '').includes(MARKER));
  if (existing) {
    if (existing.body !== body) {
      await github.rest.issues.updateComment({ ...context.repo, comment_id: existing.id, body });
    }
  } else if (!clean) {
    await github.rest.issues.createComment({ ...context.repo, issue_number: number, body });
  }
}

const teamFile = () => path.join(process.env.GITHUB_WORKSPACE ?? process.cwd(), '.github', 'TEAM_MEMBERS');

async function pullRequest({ github, context, core }) {
  const pr = context.payload.pull_request;
  if (pr.draft) return core.info(`#${pr.number} is a draft; checked when it is marked ready for review.`);
  if (isExempt(pr.user, pr.author_association, readTeam(teamFile()))) {
    return core.info(`#${pr.number}: ${pr.user.login} is exempt.`);
  }

  let result = checkPullRequest({ title: pr.title, body: pr.body });
  if (result.needsIssue) {
    // GitHub fills closingIssuesReferences from "Closes #n" and from the sidebar's Development links.
    const data = await github.graphql(
      `query($owner: String!, $repo: String!, $number: Int!) {
        repository(owner: $owner, name: $repo) {
          pullRequest(number: $number) { closingIssuesReferences(first: 1) { totalCount } }
        }
      }`,
      { ...context.repo, number: pr.number },
    );
    const linkedIssues = data.repository.pullRequest.closingIssuesReferences.totalCount;
    result = checkPullRequest({ title: pr.title, body: pr.body, linkedIssues });
  }

  const templateProblems = result.problems.length - (result.needsIssue ? 1 : 0);
  await syncLabels(github, context, pr.number, pr.labels ?? [], {
    [LABEL.template]: templateProblems > 0,
    [LABEL.issue]: result.needsIssue,
  });
  await upsertComment(github, context, pr.number, commentBody('pull request', result), result.problems.length === 0 && result.notes.length === 0);
  core.info(`#${pr.number}: ${result.problems.length} problem(s), ${result.notes.length} note(s).`);
}

async function issue({ github, context, core }) {
  const item = context.payload.issue;
  if (item.pull_request) return;
  if (isExempt(item.user, item.author_association, readTeam(teamFile()))) {
    return core.info(`#${item.number}: ${item.user.login} is exempt.`);
  }
  const result = checkIssue({ body: item.body });
  await syncLabels(github, context, item.number, item.labels ?? [], { [LABEL.template]: result.problems.length > 0 });
  await upsertComment(github, context, item.number, commentBody('issue', result), result.problems.length === 0 && result.notes.length === 0);
  core.info(`#${item.number}: ${result.problems.length} problem(s), ${result.notes.length} note(s).`);
}

module.exports = {
  checkPullRequest,
  checkIssue,
  commentBody,
  isExempt,
  readTeam,
  sections,
  hasIssueRef,
  pullRequest,
  issue,
  MARKER,
  LABEL,
};
