//! case: s28_14_0017
//! doc: spec
//! section: 28.14
//! title: a static factory may not store its scoped callback in a field of the object it returns
//! rule: a store into a `scoped` field of an object the callee constructs and returns [is] not read through (liftable)
//! cites: 28.14
//! expect: reject
//! diagnostic: callee's bound
//! issue: 9275
//! notes: Narrowed at v0.366 by proposal 0215 (Q3): formerly `run`. The remedy twin is s28_14_2719.
module Conf;

public class Registry
  private scoped _cb: (() -> ())?;

  private constructor()
  end constructor;

  public static method Create(scoped cb: () -> ()): owned Registry
    var r := new Registry();
    r._cb := cb;
    return r;
  end Create;

  public method Fire()
    _cb?();
  end Fire;
end Registry;

public class Program
  public static method Main()
    using var reg := Registry.Create(lambda() => Console.WriteLine("fired"));
    reg.Fire();
  end Main;
end Program;
