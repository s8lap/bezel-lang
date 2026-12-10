// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10526 (§11.2, Appendix A.4, v0.361) — an INTERFACE property's accessor
// may carry a BODY, and it is SILENTLY IGNORED: the read returns the
// IMPLEMENTING type's value and the author's own body never runs.
//
// The program below is issue #10526's repro (2) VERBATIM. MEASURED on the
// base (`r30-c1` @ `a8828fafb`): it compiled, linked and RAN, exiting 42 —
// the implementing class's value, not the interface's own `1` — with no
// diagnostic of any kind. §11.2 (spec line 2009): "Interface members are
// implicitly public, have no body, and end with `;`."
//
// The report points at the accessor's own BODY (the `=>`'s right-hand side).

module M;
public interface I
  property P: int get => 1;
  // CHECK: :[[@LINE-1]]:26: interface property `P` may not have a body — the accessor body would be silently ignored (§11.2)
  end P;
end I;
public class C: I
  public property P: int => 42;
  public static method Main(): int
    var c := new C();
    var i: I := c;
    return i.P;
  end Main;
end C;
