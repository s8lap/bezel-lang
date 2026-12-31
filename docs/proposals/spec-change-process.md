# The spec-change process

How a change to the language documents is asked for, decided, written, checked and merged. It covers rulings on questions, proposals, spec revisions, and editorial work on the documents. It is not part of the language definition. `CLAUDE.md` wins where the two disagree. When a step turns out to be missing here, add it here.

Section and item numbers are stable, because other documents cite them.

---

## 0. Start here

Find the kind of work, and follow its row from left to right.

| Work | First step | Then | Review | It ends with |
|---|---|---|---|---|
| A question on the spec (an issue) | read the text and the records (§8) | a ruling, posted on the issue | the next revision reviews it | the text of a revision |
| A new or changed rule of the language | a proposal (§6) | a decision by the maintainer | independent critique of the proposal | a revision that carries it |
| A revision: rulings, or an accepted proposal | classify each change (§2) | text, changelog, rule cases (§5) | independent critique of the revision (§4) | a merge, then notes on the issues |
| Editorial work: wording, examples, layout | the writing rules (§5 item 1) | a revision with a short entry | one reader checks that no rule changed | a merge |
| Work on the guides or the tour only | §5 item 5 | no revision number, no entry | one reader, if it is more than wording | a merge |
| A compiler that differs from the text | a compiler issue (§5 item 3) | no change to the documents | none | the issue |

Five rules hold for every row:

1. The text decides, not the compiler. A probe shows what the compiler does today. It is evidence for a cost, not for a rule.
2. The writer never reviews their own work. The reviewer is a separate agent that gets the text and not the writer's conclusions.
3. A merge to `main` needs the maintainer's permission for that piece of work. Permission for one piece does not cover the next. Until it is given, the work stays on its branch.
4. Merging a proposal does not accept it, and accepting it does not change the spec.
5. Report what was not done: a check that was skipped, a question left open, a compiler half that is outstanding.

---

## 1. The documents

A revision is the unit of change, from v0.NNN to v0.NNN+1. It bumps the version line of the first four documents, adds one entry to the changelog, and lands as one commit, or as a few that are pushed together.

| Document | Role | Version |
|---|---|---|
| `Bezel_Language_Spec.md` | the rules of the language | version line |
| `Bezel_Standard_Library.md` | every type, method and constant of the library | companion line |
| `Bezel_Design_Rationale.md` | the reason for each decision, and what was declined | companion line |
| `Bezel_Changelog.md` | what each revision changed; an entry is never edited after its revision | companion line, and one entry for each revision |
| `Bezel_For_Code_Generation.md` | a short reference for writing code; not normative | three pins, which move with every revision |
| `Bezel_Guide_01` to `07`, `Bezel_Tour.md` | teaching texts | a pin that moves when the text is checked again |

`docs/proposals/` is not normative.

---

## 2. Change classes

The class decides how much review a change needs. When in doubt between two classes, take the stricter one.

| Class | What it is | What it needs |
|---|---|---|
| Editorial | wording, layout, a broken link | the mechanical gate (§3), and one reader who confirms that no rule changed |
| Clarification | states a rule that the text already implies, or adds an example | the mechanical gate, and one reader who confirms that no rule changed |
| Ruling | decides a case that the text leaves open or answers in two ways | the mechanical gate, a critique (§4), and an entry with the decision, the alternatives and the reasons |
| Design change | changes a settled rule, or adds or removes a feature | an accepted proposal (§6), and then what a ruling needs |
| Ratchet | turns a warning into an error, as an earlier revision scheduled | what a ruling needs, and an entry that names both revisions |

- A clarification that decides a case is a ruling.
- A change that contradicts a recorded decision (the rationale or [`DECLINED.md`](DECLINED.md)) is a design change. It needs new evidence against the recorded reasons. Asking again is not evidence.
- A tightening that no revision scheduled is a design change, not a ratchet.

---

## 3. The mechanical gate

`scripts/spec_check.sh` runs all of it, in about a minute. Every revision and every proposal passes it before a merge. It runs:

- `scripts/check_docs.sh`: links, version lines and pins, the changelog entry, code fences, history wording, paragraph length, cited section numbers, the enumerated sets, the examples, the editor grammars and the split into site pages. `--quick` leaves out the last three while drafting.
- `scripts/check_proposals.sh`: each proposal has a row in the index, and the two agree on the status.
- The citation checks for `src/` and `tests/`.
- The rule corpus: the manifest and the coverage matrix are regenerated, every case is linted, and the corpus tools' own tests run.

The gate finds broken structure. It says nothing about whether a rule is right. That is §4.

---

## 4. The review

A ruling, a proposal and the landing of a proposal get an independent critique. The brief names the files, the questions and the evidence, and asks the reviewer to refute the text. A review covers:

1. The rule itself. Build a program that the text admits and that reads a dead object, disposes twice or leaks. Build one that it should admit and rejects.
2. The change against the rest: every passage that restates, relies on or contradicts it, in all the documents.
3. Every example and rule case, traced on each path against the text.
4. The entry: is each program that changes its verdict listed? Is each earlier decision that it touches named?
5. The evidence: rerun some probes and counts.

The verdict is ACCEPT, ACCEPT-W-NOTES or REJECT, with replacement text for each finding. The writer applies each finding or records why it is wrong. None is dropped silently. After a REJECT, the corrected text gets a second review.

A finding that a rule is missing names the closest sections and says why each falls short.

**Composition.** When one revision carries several rulings, one reviewer reads them together. Two sound rulings can still contradict each other where they meet. Text that was written beside another revision is checked against the new `main` before it lands. A ruling can become a design change that way. An edit list is applied with `scripts/apply_doc_edits.py`, which refuses an old text that does not occur exactly once.

**Models.** Use Opus at high effort for the text of a rule, for a proposal and for every review, and Sonnet for mechanical work, unless the maintainer names another.

---

## 5. What a revision leaves behind

1. **The text**, by these writing rules, which also hold for proposals and guides:

   - State the rule in force, and nothing about how it came to be. No "now", "no longer", "previously" or revision number. History goes to the changelog, and reasons go to the rationale.
   - Say nothing about the state of the compiler in the spec. The library marks a member that is not implemented (item 3).
   - Use short sentences and common words. Keep a paragraph under 150 words. Turn a list of cases into a list.
   - State a rule once. Other places point to it.
   - Give a rule that is hard to read an example, and say in a comment what is printed or rejected. The example compiles, or is marked as an error.
   - Bold is for the title that opens a paragraph. Italics are for the title of a cited passage. Neither stresses a word. A table cell has neither, except the row labels in a proposal's header table.
   - A ruling has a date and names no person. Quote nobody.
   - Check each cited section number against its heading. Use no library name that the library document does not have.

2. **The changelog entry**, at the end of `Bezel_Changelog.md`, under `### v0.NNN changelog (v0.MMM → v0.NNN)`. It has a title with the date, one bullet for each change (the rule, the issue, what was declined and why), and then the paragraphs *Classification*, *Interface deltas (Appendix E)*, *Documents touched* and *Migration*. The migration part lists every program that is newly rejected, newly admitted, newly defined or newly warned about, and every reading that was chosen. If a change lifts a check, name exactly which case it lifts. A ratchet names the revision of the warning and the revision of the error, and says what a program sees between them.

3. **An issue for what the compiler does not do yet**, with the label `spec-tracking`, the section and the revision. The spec leads the compiler on purpose ([#4454](https://github.com/s8lap/bezel-lang/issues/4454)): a question is cheapest to decide while its context is fresh. So the backlog never holds up a revision: it has no upper limit, and rulings are not frozen while the compiler catches up (`DECLINED.md`, the #4454 rows). It has to stay visible:

   - each open difference has one issue with that label;
   - a library member that is not implemented has the marker `⚠ Spec-ahead-of-implementation (#N):` in the text, with the number as a link, and its entry in `Bezel_For_Code_Generation.md` has the same number. A language rule has no marker. Its record is the issue and the failing rule case;
   - the entry's migration part names the differences of the revision.

3b. **An issue for what the compiler does and the text lacks.** Before writing that something does not exist or is not allowed, search `src/` and `tests/` for it. If the search does not settle the matter, record the question and do not claim the absence.

3c. **The rule corpus** (`tests/conformance/rules/`). A case states the verdict of the text, never that of a compiler. When a revision changes a verdict:

   - find the cases by the rule's words and by the construct, not only by the section number;
   - correct the `rule:` line, the expectation and the output together. A case that can no longer be written is deleted, and the entry says why;
   - write a case for each new rule, and for each side of its boundary. A title has at most 100 characters, and a rejecting case has a `diagnostic:` line;
   - regenerate the manifest and the coverage matrix, which `scripts/spec_check.sh` does.

4. **Notes on the issues** that the revision settles, with the commit and the section. An issue without a compiler half is closed. One with a compiler half stays open as `spec-tracking`.

5. **The guides and the reference.** When an idiom changes, correct the guide, trace its examples and move its pin. When syntax, a library member or an ownership rule changes, correct `Bezel_For_Code_Generation.md` in the same commit, since code is copied from it. A change to the guides alone is not a revision: it has no number and no entry, and the pins stay.

---

## 6. Proposals

A design change starts as `docs/proposals/NNNN-slug.md`, with the next free number.

**Contents.** The header table (status, tracking issue, target documents, the revision it was written against, class) and then: a summary, the problem with a program that shows it, the proposed rule, traced examples, the cost, the alternatives, the evidence, and the decisions to make. Write the proposed normative text in full and mark it with ▲. Mark a claim as measured or as read from the text. List every place of the documents that changes, and the rule cases that do. State the costs as plainly as the gains, and the best argument for the strongest alternative. Probes and scripts go to `docs/research/<topic>/` with a short README.

**Status.** The proposal's `Status` row and its row in [`README.md`](README.md) begin with the same word:

| Status | Meaning | Section of the index |
|---|---|---|
| `under-review` | written, not decided; also after its review and merge | Pending decision |
| `study` | evidence without a proposed rule | Pending decision |
| `accepted` | the design is approved; no document has changed | Accepted |
| `graduated-v0.NNN` | that revision carries it | Graduated |
| `declined` | decided against, with a row in `DECLINED.md` | Declined |

**Steps.**

1. Search `DECLINED.md`, the rationale and the issues for earlier decisions on the subject.
2. Collect the evidence: probes, counts of the code that changes, and every passage that states the present rule.
3. Write it, add the row to the index, and run the gate.
4. Have it reviewed (§4). Apply the findings, and add a record of the critique at the end.
5. Ask for a merge as `under-review`, with the decisions to make in the message.
6. Accept only on the maintainer's explicit word. Record the date and the choices in the file and in the index.
7. Land it as a revision. First check it against the current text, since sections and rules move. Then set the status to `graduated-v0.NNN`, move the row, and file the compiler issue.

A proposal that removes a construct lists every rule case and test that uses it.

---

## 7. Standing hazards

- The doc-example cases under `tests/conformance/` have annotations made by hand. Never regenerate them as part of another change ([#1380](https://github.com/s8lap/bezel-lang/issues/1380)). The gate extracts into a scratch folder.
- Remarks on history come back with every revision. The HISTORY check finds version numbers and a few phrases. The reviewer looks for the rest.
- A rule that moves leaves citations behind in `src/`, the tests and the scripts. Search for the old number and the old words.
- Scripts read some wording of the documents: the pointer lines of §28, the version lines, the markers. When a check fails after an edit, read what the script expects before changing either.
- A label `spec-defect` on an issue that the text already decides is wrong. The answer is a compiler issue ([#5612](https://github.com/s8lap/bezel-lang/issues/5612)).
- Two pieces of work on the documents at one time conflict in the version lines, the changelog and the coverage matrix. Land them one after the other, and regenerate the matrix instead of merging it.
- Search every way a program can reach a rule. Most errors that a review finds are a second form of the same thing: `await`, a loop, a `case`, a nullable value, a closure.

---

## 8. Questions and the review queue

The queue has two parts: the open issues with `spec-question`, `spec-defect` or `needs-owner-decision`, and the rows under *Pending decision* in the [index of proposals](README.md).

**To rule on an issue:**

1. Read every passage it cites, and search for others on the same subject. Read `DECLINED.md` and the rationale.
2. Run the program from the issue, if there is one. Record what the compiler does without treating it as the answer.
3. Choose the reading that the principles of the kernel (Appendix F) and the neighboring rules support. Prefer the simplest rule that is sound. Prefer to narrow the text over adding an exception.
4. If the answer contradicts a recorded decision or adds a rule to the language, it is a proposal, not a ruling.
5. Post the ruling: the reading, what decides it, what is declined and why, what the next revision will say, and what the compiler has to change. Then correct the labels: remove `spec-question` or `spec-defect`, and add `spec-tracking` if the compiler has to change. An issue with `needs-owner-decision` is the maintainer's to decide: post a recommendation, and leave the label.

A few rulings wait for each other and land together. Before a revision starts, check for new questions on the same subject.

`DECLINED.md` has one row for every recorded refusal, deferral and removal, wherever its reasons are kept.

---

## 9. Checklist for a revision

Before writing:

- [ ] `main` is fetched, the branch starts from it, and no other work on the documents is under way.
- [ ] Each change has its class (§2). A design change is an accepted proposal.

The text:

- [ ] A change to §36 to §41, Appendix F or §30.5 says how it stands to the kernel: derived (from which K), an extension of an axiom (which), or a new axiom with its row.
- [ ] A new compile-time rule says what it reads: the body alone, facts of other bodies (which), or the exception for generic instantiation (proposal 0105 §1). A rule that reads anything else changes that invariant: say so, with the reason.
- [ ] Every passage that restates the rule is changed, in all the documents.
- [ ] No absence is claimed without a search of `src/` and `tests/` (§5 item 3b).
- [ ] The rationale has the reason. `DECLINED.md` has a row for each new refusal, deferral or removal, and its count is right. A shipped feature leaves the deferred list of rationale §18.

The record:

- [ ] Version lines, the three pins and the changelog entry (§5 item 2).
- [ ] Rule cases (§5 item 3c), guides and reference (§5 item 5).
- [ ] `scripts/gen_editor_grammars.py`, if Appendix B changed.

Before the merge:

- [ ] Reviewed, and every finding answered (§4).
- [ ] `scripts/spec_check.sh` passes on the final commit.
- [ ] The commit has its one trailer line, and the branch is pushed.
- [ ] The maintainer has given permission to merge this work.

**Landing.** Push the branch to `main` as a fast-forward. The Docs site workflow (`.github/workflows/docs-site.yml`) then builds and publishes the site; confirm that it succeeded.

After the merge:

- [ ] Notes on the issues (§5 item 4), and issues for the compiler (§5 item 3).
- [ ] The proposal's status and its row in the index, if one graduated.
- [ ] A report: what changed, what is newly rejected, and what is still open.

---

## 10. The subtraction review

Most removals from the language came about through a defect or through a proposal on another subject. So every twenty revisions one pass asks a single question of the whole surface: what no longer earns its place? The interval is counted in revisions, because they are what adds surface. It runs from the last pass, which the changelog records: v0.338, with proposals 0181 to 0186. Each pass updates this line. A pass may be skipped or moved.

A feature that stays needs a reason as much as one that goes. The evidence is real programs. That the compiler does not implement a feature is no reason to remove it: such a feature is kept and marked (§5 item 3).

The pass ends with a proposal, or with a record that nothing goes. It removes nothing by itself.
