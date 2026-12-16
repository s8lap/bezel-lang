//! case: s26_4_6105
//! doc: spec
//! section: 26.4
//! title: the head binding shadows a same-named type in scope and the clause names the parameter
//! rule: shadowing any same-named type in scope
//! cites: 26.4, 14.2
//! expect: accept
//! notes: Admitting twin for #10642 (shadowing).
module Conf;
public class T
end T;
public interface IFoo<T2>
end IFoo;
extension IFoo<T> where T: class
  public method M(): int => 0;
end;
