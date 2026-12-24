//! case: s7_3_6302
//! doc: spec
//! section: 7.3
//! title: a nullable message at a base chain into a user exception base is refused
//! rule: Assigning `null` to a non-nullable target is a compile error.
//! cites: 7.3, 31.4, 12.8
//! expect: reject
//! diagnostic: is nullable but the target type is non-nullable
//! notes: r49-m72-7233 corpus-candidates/s7_3_6830.bzl, trimmed to the one
//!   ground the rule decides.
//!   `BaseEx`'s message parameter is non-nullable too, so the nullable `m`
//!   at the `base(m)` chain into it is refused at the same binding.

module Conf;
public class BaseEx: Exception
  public constructor(m: string) base(m); end constructor;
end BaseEx;
public class DerivedEx: BaseEx
  public constructor(m: string?) base(m); end constructor;
end DerivedEx;
public class Program
  public static method Main()
    var ex := new DerivedEx(null);
  end Main;
end Program;
