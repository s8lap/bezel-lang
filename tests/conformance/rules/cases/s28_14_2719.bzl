//! case: s28_14_2719
//! doc: spec
//! section: 28.14
//! title: a static factory forwards its scoped callback to the constructor it returns
//! rule: A forward whose call is the value the callee returns … is severed by the returned object
//! cites: 28.14
//! expect: run
//! stdout: fired
//! issue: 9275
module Conf;

public class Registry
  private scoped _cb: (() -> ())?;

  private constructor(scoped cb: () -> ())
    _cb := cb;
  end constructor;

  public static method Create(scoped cb: () -> ()): owned Registry => new Registry(cb);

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
