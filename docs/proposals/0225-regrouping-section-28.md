# Proposal 0225 — Regrouping section 28 into six chapters and an appendix

| | |
|---|---|
| **Status** | accepted — 2026-12-23, with the three decisions of §7 as recommended; step 0 (the corrections) is spec v0.373 step 1 (the move) is spec v0.374, and step 2 (the split) is spec v0.375; step 3 follows as later revisions touch the sentences |
| **Tracking issue** | none yet |
| **Target documents** | spec §28 (all of it), new §36–§41 and Appendix F, the table of contents, and the visible section numbers in links to §28 across the spec, stdlib, rationale, code-generation reference and guides. The changelog is not edited. |
| **Written against** | spec v0.372 |
| **Change class** | Clarification (spec-change process §2): text is moved and split into shorter paragraphs, and no rule changes. It is written as a proposal because it changes how the spec is cited. |

Unprefixed § are language-spec sections at v0.372. MEASURED marks a count taken on that revision.

## 0. Summary

§28, Resource Management, is 74,232 of the spec's 321,795 words. The next largest chapter has 29,339. It holds rules on six different subjects, and rules on one subject are often in several of its sections. This proposal does three things, in order:

1. Move the text of §28 unchanged into six new chapters, §36 to §41, and an appendix. §28 stays as a short overview in which every old section number points to its new place.
2. Split the long paragraphs and add headings, with every sentence kept as it is.
3. Reword single sentences where they need it, each as an ordinary clarification.

A script can prove that the first two steps change no word. Chapter 38, Moving and replacing, is done as a sample: [moved and split](0225-sample/chapter-38-split.md). A [full rewrite of the same chapter](0225-sample/chapter-38.md) was tried as well, and is not recommended (§5).

## 1. The problem

MEASURED on v0.372:

- The numbering inside §28 follows the order in which rules were added. How a value moves is in §28.3.7, §28.7, §28.8 and §28.8.1, with other subjects between them. What ends a borrow is in §28.2, §28.3.8, §28.3.9, §28.7 and §28.15.
- §28.3 alone has thirteen parts, and its first part is the formal model (the principles K1 to K9 and the axioms A1 to A15). A reader who looks up a rule meets the model first.
- 79 paragraphs have over 200 words, 25,274 words together. The longest has 916.

## 2. The new chapters

| New | Title | What it holds, by today's number | Words |
|---|---|---|---|
| §28 | Resource Management | the overview, and one line for each old section number | short |
| §36 | Owned and borrowed values | the opening of §28, §28.1, the opening of §28.3, §28.3.3–§28.3.6, §28.5 | 15,921 |
| §37 | Disposal | §28.2, §28.3.10, §28.3.11 (its first half), §28.3.13, §28.4, §28.6, §28.9, §28.10, §28.12 | 15,299 |
| §38 | Moving and replacing | §28.3.7, §28.7, §28.8, §28.8.1 | 4,439 |
| §39 | Borrowing | §28.3.8, §28.3.9, §28.3.12, and the three rules on using a borrow whose value has ended (in §28.2 and §28.7), deferred activation (in §28.3.11) | 16,322 |
| §40 | Storing borrows | §28.14, §28.15 | 9,614 |
| §41 | Owning collections and shared ownership | §28.11, §28.13 | 4,904 |
| Appendix F | The ownership kernel | §28.3.1, §28.3.2 | 7,733 |

- The kernel and the axioms stay normative, and K1–K9 and A1–A15 keep their numbers. The consume table is part of the kernel and moves with it. The announcement table goes to §36, which opens with links to both.
- Inside a chapter, numbered clauses keep their numbers and named paragraphs keep their names. "*Pending tasks* clause 8" stays a correct citation.
- The new chapters come after Choices (§35), since the numbers 29 to 35 are taken. In reading order that is late. The overview in §28 stays where it is and sends the reader on, and the site lists the ownership chapters under a heading of their own.

## 3. What happens to citations

MEASURED: §28 is cited 19,260 times in `src/`, 20,160 times in `tests/`, 293 times in scripts, 4,420 times in the documents and 5,972 times in proposals.

| Carrier | What changes |
|---|---|
| Links in the documents | Nothing breaks. An anchor moves with its text, so every `#sec-…` link still leads to the rule. The visible number is updated by a script that reads it off the anchor. |
| Bare numbers in `src/` and `tests/` | Nothing is edited. Every old heading stays in §28 as one line: "### 28.7 Reassigning owned fields and locals. Now §38.5; the rules on using a borrow afterwards are §39.4." `check_src_citations.py` reads headings, so those citations still resolve. New code cites the new numbers. |
| Compiler messages | Unchanged at first. 874 source lines have a §28 number inside a string, and tests pin many of the texts. A user who follows one lands on the old line and goes on from there. Updating them is compiler work for a later campaign. |
| The rule corpus | 2,831 cases carry §28 in their ids, and the lint requires a case's section to match its id. Ids stay. The coverage matrix reads a small table from old to new numbers, so that each case counts under the section its rule is in. New cases use the new numbers. |
| Proposals and the changelog | Not edited. They cite the spec at a revision. |

One check gets weaker. `check_src_citations.py` compares a cited clause number with the clauses of the section, and a one-line section has none. It has to read the same table from old to new numbers.

## 4. The steps

**Step 0, corrections.** The work on the sample found five sentences of today's text that are wrong or too broad (§5). They are corrected first, in a revision of their own (v0.373), so that the later steps stay free of rule changes. Both samples show the text of v0.372.

**Step 1, the move.** One revision. The text goes to its new place unchanged, apart from headings, visible section numbers and a few phrases such as "below" and "this chapter". A script proves it: with numbers and headings set aside, the paragraphs before and after are the same set, and the few exceptions are listed in the commit.

**Step 2, the split.** One revision, or one for each chapter. Long paragraphs are divided between sentences, and headings are added. A script proves that the words are the same and in the same order. The corpus needs no change, since a quoted sentence stays word for word what it was.

**Step 3, single sentences.** MEASURED: the 79 long paragraphs hold 512 sentences, with a median of 40 words. 45 of them have over 100 words, and no split between sentences helps those. They are reworded a few at a time, as clarifications with a reviewer, when a revision touches their section. MEASURED: 2,274 of the 2,831 cases in the corpus quote §28 word for word, so a reworded sentence can also mean a new quote.

## 5. What the two samples show

| | Today | Moved and split | Rewritten |
|---|---|---|---|
| Words, without the two rules that go to §39 | 4,439 | 4,439 | 4,035 |
| Longest paragraph | 363 | 146 | 133 |
| Paragraphs over 200 words | 9 | 0 | 0 |
| Paragraphs over 100 words | 13 | 3 | 2 |
| Rules changed by accident | | none, proved by script | 9, found in two readings |

The rewritten sample reads better: conditions stand in lists and tables, and two duplicate programs are gone. But it changed rules.

- The first reviewer compared it with the old text sentence by sentence and found 13 differences. Five changed a rule.
- After the repairs, a second reviewer found ten more, and four changed a rule. Three of the four came from sentences that the first round of repairs had put in or altered.

All of them are repaired, but no third reading has been made. This was the second smallest of the seven parts, and its paragraphs are not the densest. A rewrite of all of §28 would be about sixteen times as much text. Most of the benefit comes from the move and the split, and those can be proved.

The comparison also found five sentences of today's text that are wrong or too broad:

1. §28.8.1 says of a `move` that takes a borrowed value that "the `move` itself is not frozen, and a later transfer by the taker is". By §28.3.9 a `move` that stands directly at another frozen position is frozen, and a later `move` into a local or store into an owned field is, in general, not.
2. §28.3.7 says that an unmarked read of a named owned binding in a local binding is a borrow. K3.13 says so of class-typed bindings only; a move-only value moves. Under `using var` the unmarked read is an error (§28.10).
3. §28.8.1 lists the bare field name, `move _resource`, among the forms of a named binding, and rejects those at marker-free positions. Read literally, that rejects the section's own example `return move _log;`. By A.7 it is a field `move`.
4. §28.3.7 says that every position of the consume table transfers ownership. An explicit disposal (K3.9) ends it.
5. §28.7 speaks of the "moved-from-slot accounting" of an owning inline array. A slot is never moved-from (K9.2, §15.3).

One point is open in today's text: §28.7 does not say whether an assignment to an `out owned` slot is frozen while a borrow of its value is live. It is settled with the corrections: the slot is the callee's own for the call, so it is frozen as a local is, and the compiler already does this.

## 6. Alternatives

1. Leave §28 as it is and only split its pages on the site. That is done since v0.372 and helps with loading and searching. Rules on one subject stay apart.
2. Put the new chapters where §28 is and renumber §29 to §35. The reading order is better. But `src/` and `tests/` cite those seven chapters 18,360 times, and each citation would then name a different, existing chapter. No check could tell a stale one from a correct one.
3. Regroup inside §28 under new subsection numbers (§28.16 and up). It avoids new chapters but keeps one chapter of 74,000 words, with old and new numbers mixed.
4. Rewrite the chapters in full. The text would be shorter and clearer, at the risk that §5 shows.
5. Split without moving. The long paragraphs go, and the spread of one subject over several sections stays.

## 7. Decisions

All three are accepted as recommended (2026-12-23).

1. The six chapters and the appendix of §2, numbered §36 to §41 after Choices. Recommended: yes.
2. Corrections first, then the move, with the old numbers kept as one-line pointers. Recommended: yes.
3. The split with every sentence kept, and no full rewrite. Recommended: yes.
