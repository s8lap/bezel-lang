//! case: s31_1_9501
//! doc: spec
//! section: 31.1
//! title: an interface-typed parameter is not an Exception argument for the
//!   cause position
//! rule: no interface derives from `Exception`
//! cites: 31.1, 31.4, 5.1
//! expect: reject
//! diagnostic: `Exception` constructor has a type that is not implicitly convertible
//! notes: Harvested from the rev-m47-ff1
//!   (reject_cause_is_interface_param_not_catch_binding) review
//!   (corpus-candidates).
module Conf;
// trace: 31.1: no interface derives from Exception, and the (message, cause: Exception) constructor of 31.4
//   takes an Exception; only a catch binding over an interface arm is typed at Exception (31.2.1). A
//   parameter of type IFailure has the interface type, 5.1 gives no conversion from an interface to a class,
//   so `new Exception("w", t)` is rejected at the cause argument.
public class Program
  public static method W(t: IFailure): owned Exception
    return new Exception("w", t);
  end W;
  public static method Main(): int
    return 0;
  end Main;
end Program;
