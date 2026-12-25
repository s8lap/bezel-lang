//! case: s12_4_6401
//! doc: spec
//! section: 12.4
//! title: a sealed override that also implements an interface member is admitted
//! rule: A `sealed override` names a virtual member to override, under §12.1's override-matching rule, like any other `override`.
//! cites: 12.4, 12.1, 11.2
//! expect: run
//! stdout: 2
//! notes: r49-m79-11330 src/p10934_v11.bzl.  The base declares the member
//!   `virtual`, so the `sealed override` has a target and also fills the
//!   interface's obligation; the call through the interface answers "2".

module Conf;
public interface ICount
  method Count(): int;
end ICount;
public class Base
  public virtual method Count(): int => 1;
end Base;
public sealed class Two: Base, ICount
  public sealed override method Count(): int => 2;
end Two;
public class Program
  public static method Main(): int
    using var t := new Two();
    var c: ICount := t;
    Console.WriteLine(c.Count().ToString());
    return 0;
  end Main;
end Program;
