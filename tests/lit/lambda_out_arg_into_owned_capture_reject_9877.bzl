// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// Spec §28.3 *Captured owned bindings* (v0.360), §22.3: inside a closure a
// captured owned binding is borrow-state and "assignment to it ... [is a]
// compile error"; a `ref` / `out` argument naming it is a write to it, the
// second spelling of `b := e`, and is rejected with the `:=` form's text
// (#9877; MEASURED accepted + ASan heap-use-after-free on r30-c1).
module M;
class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;
class Program
  public static method Fill(out p: Pt?) p := null; end Fill;
  public static method A(): int
    using var d := new OwningDictionary<string, Pt>();
    d.Add("k", new Pt(3));
    var b: Pt? := null;
    b := new Pt(5);
    var f := lambda() => d.TryGetValue("k", out b);
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to captured owned binding `b` inside a closure
    // CHECK-SAME: (§28.3, v0.184)
    var ok := f();
    return b!.v;
  end A;
  public static method B(): int
    var c: Pt? := null;
    c := new Pt(5);
    var g := lambda() => do Fill(out c); end;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to captured owned binding `c` inside a closure
    g();
    return 0;
  end B;
end Program;
