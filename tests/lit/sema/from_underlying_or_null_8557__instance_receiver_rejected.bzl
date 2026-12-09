// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #8557 (§10.4, v0.361; §11.3 / §12.1): the compiler-provided tier is
// declared `public static method …` — `FromUnderlyingOrNull(value: U): E?`
// among them — so the RECEIVER must NAME the enum type. An INSTANCE receiver
// (`c.FromUnderlyingOrNull(1)`) is not a member access the language admits:
// it falls through to the ordinary "no member" reject, exactly as it does
// for every member that does NOT exist.
//
// The reject must stay a REJECT: a clean rejection, not a silently-accepted
// call that lowers to a zero-initialized slot (the #2434 / #2477 fallback),
// which is how the program printed a WRONG value before this fix.
//
// The two sibling members of the tier got the same reject in #3862
// (tests/lit/sema/enum_name_pair_3862__*_instance_receiver_rejected.bzl).

module M;

enum Color Red, Green; end Color;

class C public static method Main(): int
  var c := Color.Red;
  var x := c.FromUnderlyingOrNull(1);
  return 0;
end Main; end C;

// CHECK: :{{[0-9]+}}:{{[0-9]+}}: no member `FromUnderlyingOrNull` on type `Color`
