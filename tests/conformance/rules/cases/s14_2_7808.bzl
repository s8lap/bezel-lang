//! case: s14_2_7808
//! doc: spec
//! section: 14.2
//! title: a cycle among type-parameter bounds is a compile error at the declaration (#10172)
//! rule: or a cycle among type-parameter bounds
//! cites: 14.2
//! expect: reject
//! diagnostic: cyclic
module Conf;

public static class GN
  public static method Interp<T, U>(v: T): string where T: U where U: T
    return "x";
  end Interp;
end GN;

public class Program
  public static method Main()
  end Main;
end Program;
