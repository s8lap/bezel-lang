//! case: s2_8_2_6301
//! doc: spec
//! section: 2.8.2
//! title: an imported generic class is instantiated at the consumer's type arguments
//! rule: Instantiate every public generic type and generic method at arbitrary module-external type arguments satisfying the declared constraints.
//! cites: 2.8.2, 14.1, 2.5
//! expect: run
//! stdout: 5
//! notes: r49-10019-rebase corpus-candidates/d_first_z_string (lib.bzl is the
//!   dependency, main.bzl the importing module).
//!   `D<string>` is instantiated from the imported module at the consumer's
//!   type arguments and the inherited member reads at that instantiation,
//!   so the first line is "5".

module Conf;
import d_first_z_string_lib;
public class Program
  public static method Main(): int
    using var d := F.Make();
    Console.WriteLine(d.Get().ToString());
    return 0;
  end Main;
end Program;
