//! case: s27_5_9619
//! doc: spec
//! section: 27.5
//! title: a string captured by a lambda stored in an owned field, returned by name, stays readable
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 2180
//! issue: 9754
//! notes: Harvested from the #9754 review (r43-rev-c208-9754, probe r16). The lambdas are stored in the instance's owned array and called through Sum after every Mk has returned. Trace: returned lengths 1090, stored lambdas 1090. Total 2180. The stored closures are called after every Mk frame has returned; a freed string would be read there (an ASan use-after-free on the pre-fix compiler, so the plain corpus run may or may not show it). Sum of len("abc"+n) over n = 0..199 is 1090 (10 one-digit, 90 two-digit, 100 three-digit values).
module Conf;

public class Box
  private owned _fs: Array<() -> int>;

  public constructor()
    _fs := new Array<() -> int>();
  end constructor;

  public method Mk(n: int): string
    var s := "abc" + n.ToString();
    _fs.Add(lambda() => s.Length);
    return s;
  end Mk;

  public method Sum(): int
    var t := 0;
    var j := 0;
    while j < _fs.Count do
      t := t + _fs[j]();
      j := j + 1;
    end;
    return t;
  end Sum;
end Box;

public class Program
  public static method Main()
    using var b := new Box();
    var total := 0;
    var i := 0;
    while i < 200 do
      var r := b.Mk(i);
      total := total + r.Length;
      i := i + 1;
    end;
    total := total + b.Sum();
    Console.WriteLine(total);
  end Main;
end Program;
