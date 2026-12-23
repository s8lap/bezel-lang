#!/usr/bin/env python3
"""The edits proposal 0223 would make to the spec and the standard library, as (label, file, old, new), and their word count.
Each old text must occur once at the base (spec v0.370); it is given as its first and last words, joined by ' ... ', and the
whole passage between them is replaced. Section links are left out of the new texts and of the count on both sides: a link's
target is not a word.    python3 -I edits.py [--show]"""
import re, os, sys
D = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../..')) + '/'
S, L = 'Bezel_Language_Spec.md', 'Bezel_Standard_Library.md'
E = [
# --- 9.7
('9.7 generic paragraph: its class example', S, 'a `class Keep<T>` whose `Put(a: T)` stores ... the diagnostic naming the store.',
 'a `class Keep<T>` whose `Put(scoped a: T)` stores `a` into a `_last: T` field is admitted at the declaration and bounded alike at `Keep<Item>` and `Keep<Pair>` (§28.15).'),
('9.7 temporary bullet', S, '- A borrow-bearing record may not be constructed from a temporary bound ... bind the stream first).',
 '- A temporary lasts to the end of its full expression (K8.4), and so may a record that borrows it. `Sum(new Bag([10, 20, 30]))` is admitted; `var b := new Bag([10, 20, 30]);`, where `record Bag(Items: Array<int>)`, is rejected: bind the array to a local first.'),
('9.7 instance-field bullet', S, '- A borrow-bearing record value may not be stored in an instance field ... box at such a substitution.',
 '- Stored in an instance field of a class or in a collection, the value gives its sources to the instance or collection that holds it, which §28.15 then bounds as it bounds one that holds a class-typed borrow. Three kinds of position stay closed to it: a static field and a position declared `Object` or an interface, below, and the positions of a task or an async event (§30.1, §30.5, stdlib §6.5; a `CancellationToken` excepted, §30.8), whose lifetime no source bounds.'),
('9.7 erasing bullet: its ground', S, 'the declared type announces no borrow, so no rule reading the position — ... admits no value that holds borrows.',
 'the declared type announces no borrow, and a callee may hand a plain parameter to a task that it leaves running, which a parameter declared at the value\'s own type cannot reach (§30.1).'),
('9.7 static bullet: spans', S, 'so neither this exception nor the instance-field bullet\'s identical admission ... or in a class instance field at all.',
 'so this exception is not reachable for it. The spans are that case, each declaring a non-nullable `Buffer` or `Source` (stdlib §4.14, §4.15).'),
('9.7 return bullet: a pointer', S, '(the no-temporary-source bullet above)', '(K8.4)'),
('9.7 capture bullet', S, '- A borrow-bearing record may not be captured by a closure that escapes ... are bounded by them.', ''),
('9.7 collection bullet', S, '- A borrow-bearing record value may be copied into a collection only when ... bezel-lang/issues/5693)).', ''),
('9.7 example: Holder.Keep', S, 'public method Keep(i: Item) => _pair := new Pair(i);      // error (instance-field bullet)',
 'public method Keep(scoped i: Item) => _pair := new Pair(i);   // admitted: a later store (§28.15)'),
('9.7 closing paragraph', S, 'these rules are automatic and require no annotation. (Asynchronous ... single stdlib-certified exception, [§30.8](#sec-cancellation).)',
 'these rules are automatic and require no annotation.'),
# --- 8.6, 15, 35, 28.3, 28.11, 28.14, 30
('K8.4: a construction is no escape', S, 'a borrow-bearing record\'s field or a holds-borrows choice\'s payload ([§9.7](#sec-records-and-disposal), [§35.4](#sec-choice-classification)), a `scoped`', 'a `scoped`'),
('8.6 boxing: the ground', S, 'and a callee receiving one cannot tell a box ... \'s instance-field bullet).',
 'and a callee may hand a plain parameter to a task that it leaves running (§9.7).'),
('15.1.2: positions of an element', S, 'a `[2]Pair` value is stored in a class instance field, in a static field, or in a longer-lived collection only where',
 'a `[2]Pair` value is stored in a static field only where'),
('15.3 field placement: the ban', S, 'The borrow-free condition has exactly one non-vacuous case: ... and is unaffected.',
 'An owning choice that holds borrows (§35.4) makes its class borrow-bearing (§28.15).'),
('35.4 holds-borrows: the list', S, 'may not be stored in a class instance field or (outside the null-source form) a static field; is constrained in returns, closures, and collection copies;',
 'may not be stored in a static field outside the null-source form; is constrained in returns and closures;'),
('35.4 owning choices: the ban', S, '— an owning choice that holds borrows may not be a class field ... would let the borrows outlive their sources) —', '—'),
('28.3 property stores', S, '§9.7](#sec-records-and-disposal)\'s instance-field bullet and [§28.6', None),
('28.11 value-copy: the bullet', S, '— at a class or interface element type under this rule, at a value type that holds borrows under [§9.7](#sec-records-and-disposal)\'s collection bullet.', '.'),
('28.11 GetOrAdd: the copy rule', S, '; at a borrow-bearing value type the copy rule of [§9.7](#sec-records-and-disposal) reads the same sources.', '.'),
('28.14 scoped at an interface: the test', S, 'and is admitted exactly where [§9.7](#sec-records-and-disposal)\'s instance-field bullet admits storing the value in an instance field of a class: a value that is not borrow-bearing, or one in that bullet\'s null-source form',
 'and is admitted where the value is not borrow-bearing or is in the null-source form'),
('30.1 across suspension: the posture', S, '([§9.7](#sec-records-and-disposal)\'s instance-field bullet states the posture; a value', '(a value'),
('30.5 row: the ground', S, ', and a value type that holds borrows is stored past its bound at no position ([§9.7](#sec-records-and-disposal)\'s instance-field bullet), so a non-`async`',
 ', so a non-`async`'),
# --- 28.15
('28.15 clause 1: a borrow field', S, 'is a class or interface type that is not runtime-managed ([§28.9](#sec-runtime-managed-types)). `Object` and every interface type are such types;',
 'is a class or interface type that is not runtime-managed (§28.9), or a value type that holds borrows (§3.6), a span and a `CancellationToken` among them. `Object` and every interface type are such types;'),
('28.15 clause 3: a store member', S, 'a method, constructor or indexer with a class- or interface-typed `scoped` parameter ([§28.14](#sec-scoped-callback-parameters)), or a settable instance property or indexer, not `set(owned)`, whose type is a class or interface type that is not runtime-managed.',
 'a method, constructor or indexer with a `scoped` parameter (§28.14) of one of clause 1\'s types, or a settable instance property or indexer, not `set(owned)`, of one.'),
('28.15 later store: the types', S, 'an argument at a class- or interface-typed `scoped` parameter, which adds', 'an argument at a `scoped` parameter that is not a callback, which adds'),
('28.15 callee side: the types', S, 'A borrow sourced at a plain class- or interface-typed parameter — the parameter, a borrow reached through it, or an instance that carries it —',
 'A borrow sourced at a plain parameter of a class or interface type — the parameter, a borrow reached through it, or an instance that carries it — and a borrow that a plain parameter of a value type that holds borrows carries,'),
('28.15 self-source (new sentence)', S, 'an owner\'s child may hold a borrow of its owner.',
 'an owner\'s child may hold a borrow of its owner. A value that holds a borrow of what an `owned` field or slot of an object holds is not stored in a field or collection of that object: `_view := _buf.AsSpan();` over an owned `_buf` is a compile error, and so is `d.SetView(scoped d.Span())`. Derive the value where it is used. An element or field that is read back and stored again in the same object is not such a value.'),
('28.15 generic store: the substitutions', S, 'read at each instantiation that substitutes a class or interface type (', 'read at each instantiation that substitutes a class or interface type or a value type that holds borrows ('),
('28.14 scoped construction: the types', S, 'a class- or interface-typed parameter may be declared `scoped`', 'a parameter of a class or interface type, or of a value type that holds borrows, may be declared `scoped`'),
# --- stdlib
('stdlib 1: borrowing collections', L, 'is a class or interface type that is not runtime-managed;', 'is a class or interface type that is not runtime-managed, or a value type that holds borrows;'),
('stdlib 4.16 ToArray: the bullet', L, '(language spec [§9.7](Bezel_Language_Spec.md#sec-records-and-disposal)\'s collection bullet for a value type that holds borrows, [§28.11](Bezel_Language_Spec.md#sec-borrowing-collections)\'s *Storing a borrow* for a class or interf', None),
('stdlib 6.5: the posture', L, ', and a value type that holds borrows is stored past its bound at no position ([§9.7](Bezel_Language_Spec.md#sec-records-and-disposal)\'s instance-field bullet;', ' ('),
]
PLAIN = lambda s: re.sub(r'\]\([^)]*\)', ']', s)
W = lambda s: len(PLAIN(s).split())
def locate(text, old):
    if ' ... ' not in old:
        assert text.count(old) == 1, (text.count(old), old); return old
    a, b = old.split(' ... '); assert text.count(a) == 1, (text.count(a), a)
    i = text.index(a); j = text.index(b, i) + len(b); assert '\n' not in text[i:j], a
    return text[i:j]
if __name__ == '__main__':
    out = add = 0; docs = {f: open(D + f).read() for f in (S, L)}
    for label, f, old, new in E:
        o = locate(docs[f], old)
        if new is None: print(f'{"":>5} {"":>5}  {label}: a pointer to respell, no change in length'); continue
        r, n = W(o), W(new); out += r; add += n; print(f'{-r:5} {n:+5}  {label}')
        if '--show' in sys.argv: print('   OLD', PLAIN(o), '\n   NEW', new, '\n')
        docs[f] = docs[f].replace(o, new)
    print(f'{-out:5} {add:+5}  total; net {add - out:+}')
    new_ = sum(W(n) - W(locate(open(D + f).read(), o)) for l, f, o, n in E if n is not None and l.startswith(('28.15', '28.14 scoped con', 'stdlib 1')))
    print(f'of which the additions to 28.15, 28.14 and stdlib 1: {new_:+}')
