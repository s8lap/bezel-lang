//! case: s27_3_9822
//! doc: spec
//! section: 27.3
//! title: a lambda literal at a generic indexer's `() -> T?` parameter converts its body after substitution
//! rule: at a call argument the same check applies to the slot after [§14.5](#sec-type-argument-inference)'s substitution — the body is typed, and its inferred return type must equal the target's return slot or implicitly convert to it
//! cites: 27.3, 14.5, 5.1
//! expect: run
//! stdout: 256
//! notes: Harvested from the #9264 review (r43-rev-m137-9264, p3_generic). At `C<int>` the slot `() -> T?` is `() -> int?` after substitution; the lambda's `int` body converts to it (5.1), so the getter sees 256 and returns it. The default(T) arm would print 0.
module Conf;

public class C<T>
  public property this[f: () -> T?]: T
    get => do
      var s := f();
      if s <> null then
        return s!;
      end if;
      return default(T);
    end;
  end;

  public constructor()
  end constructor;
end C;

public class Program
  public static method Main()
    using var c := new C<int>();
    Console.WriteLine(c[lambda() => 256]);
  end Main;
end Program;
