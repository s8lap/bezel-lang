// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10133 (§22.3 / A.4, v0.361) — the CONTEXTUAL modifier `scoped` in
// front of ANOTHER modifier word (`scoped owned item: Widget`) is read with
// `scoped` as the NAME, so the rest of the slot cascades.
//
// §22.3: "The combination `out owned` is the only modifier compound; the
// others are mutually exclusive." A.4's
// `ParamModifiers ::= "ref" | "out" "owned"? | "owned" | "scoped"` therefore
// admits ONE modifier, and A.4's name slot
// `Param ::= ParamModifiers? Identifier ":" Type` admits ONE word — an
// Identifier.
//
// `scoped` is CONTEXTUAL (Appendix B.2): it is lexed as an Identifier, so it
// is the modifier exactly when a NAME follows it (issue #10014). A RESERVED
// word may not be an identifier (§1.4), so with `owned` behind it `scoped`
// cannot be the name — the slot's only reading left is the modifier PAIR,
// which §22.3 rejects.
//
// MEASURED pre-fix (r30-c1): THREE error lines —
//
//   :6:30: expected ':' after parameter name
//   :6:40: expected ')' to close parameter list
//   :6:48: expected expression
//
// Post-fix: ONE error, at the pair's FIRST word (line 6, column 23).
module Probe.ScopedOwnedParam;

public class Widget
end Widget;

public class Registry
  public method Store(scoped owned item: Widget)
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `scoped owned` is not a valid parameter modifier
    // CHECK-SAME: `out owned` is the only modifier compound
    // CHECK-SAME: the others are mutually exclusive
    // CHECK-SAME: (§22.3); keep one modifier
    // CHECK-NOT: expected ':' after parameter name
    // CHECK-NOT: expected ')' to close parameter list
    // CHECK-NOT: expected expression
  end Store;
end Registry;
