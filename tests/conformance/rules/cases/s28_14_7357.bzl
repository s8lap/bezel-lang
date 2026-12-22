//! case: s28_14_7357
//! doc: spec
//! section: 28.14
//! title: a scoped callback passed to a constructor placed in an owned field of this is admitted
//! rule: a call whose result is directly assigned to an `owned` field of `this`
//!   (form 3, or form 1 composed with its placement)
//! cites: 28.14, 22.10
//! expect: run
//! stdout: 890
//! issue: 9275
//! notes: Formerly `reject` (it pinned the #8803 fix). Flipped at v0.366 by
//!   proposal 0215 (Q8).
module Conf;

public class B
  private scoped _f: () -> int;
  public constructor(scoped f: () -> int) _f := f; end;
  public method Run(): int => _f();
end;

public class E : B
  private owned _o: B;
  public constructor(scoped f: () -> int) base(f); _o := new B(f); end;
end;

public static class Program
  public static method Main(): int
    var i := 0; var tot := 0;
    while i < 200 do
      var s := "hi" + i.ToString();
      using var k := new E(lambda(): int => s.Length);
      tot := tot + k.Run();
      i := i + 1;
    end;
    Console.Write(tot);
    return 0;
  end;
end;
