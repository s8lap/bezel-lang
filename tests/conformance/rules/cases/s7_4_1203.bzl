//! case: s7_4_1203
//! doc: spec
//! section: 7.4
//! title: a re-test after the implicit disposal observes the store the destructor's closure made
//! rule: the block performs any operation that can transfer control to user code: ... an implicit disposal (a discard, a scope-end or drop-on-overwrite disposal, or an unbound temporary's at the end of its full expression ...)
//! cites: 7.4, 28.2
//! expect: run
//! stdout: True
//! issue: 7433
module Conf;

public class Guard
  private scoped _f: (() -> ())?;
  public constructor() end constructor;
  public method Arm(scoped f: () -> ())
    _f := f;
  end Arm;
  destructor
    _f?();
  end destructor;
end Guard;

public class Host
  private owned _g: Guard? := new Guard();
  public method Run()
    var x: string? := "abc";
    _g?.Arm(lambda() => do x := null; end);
    if x <> null then
      _g := null;
      Console.WriteLine(x = null);
    end if;
  end Run;
end Host;

public class Program
  public static method Main()
    using var h := new Host();
    h.Run();
  end Main;
end Program;
