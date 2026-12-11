//! case: s27_1_1_9703
//! doc: spec
//! section: 27.1.1
//! title: a (string?) -> bool lambda is usable where (string) -> bool is expected
//! rule: and a `(string?) -> ()` value where `(string) -> ()` is
//! cites: 27.1.1, 27.3
//! expect: run
//! output: 0
//!   1
//! notes: Harvested from rev-m122 (cand_s27_1_1_lambda_string_param_twin; #10594). Admitting twin of the
//!   two reject rows: a string parameter slot relates by the nullable view.
module Conf;
// trace: A `string` parameter slot relates by the nullable view alone, so a `(string?) -> bool` value is usable where `(string) -> bool` is expected. Take passes "x": the first lambda tests `"x" = null`, false, so Take returns 0; the second tests `"x" <> null`, true, so Take returns 1. Lines: 0, 1.
public class Helper
  public static method Take(f: (string) -> bool): int
    if f("x") then return 1; end if;
    return 0;
  end Take;
end Helper;
public class Program
  public static method Main()
    Console.WriteLine(Helper.Take(lambda(s: string?) => s = null));
    Console.WriteLine(Helper.Take(lambda(s: string?) => s <> null));
  end Main;
end Program;
