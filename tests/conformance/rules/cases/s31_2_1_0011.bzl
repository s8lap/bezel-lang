//! case: s31_2_1_0011
//! doc: spec
//! section: 31.2.1
//! title: a binding over an IFailure arm chains as a cause
//! rule: a binding arm over an interface binds `name` at `Exception` … The binding
//!   therefore reads `Message`, is an argument where an `Exception` is
//!   expected, and chains as a cause (§31.4), whatever interface selected it.
//! cites: 31.2.1, 31.4
//! expect: run
//! stdout: 1
//! issue: 8415
//! notes: The raised exception is `IOException`, one of the library's
//!   `IFailure`-marked classes (stdlib §1 *The failure marker*: "The
//!   `IFailure`-marked classes this document declares are `IOException` and
//!   the classes deriving from it (§7.5) …"), because an `IFailure` arm
//!   takes an `IFailure`-marked exception and lets every other one pass
//!   (spec §31.4 *The failure marker*): a `FormatException` "makes no
//!   statement" (stdlib §2.17) and so never reaches the arm at all.
module Conf;

import System.IO;

public class LoadError: Exception, IFailure
  public constructor(message: string, cause: Exception) base(message, cause);
  end constructor;
end LoadError;

public class Program
  public static method Load(): int
    try
      throw new IOException("cannot load");
    catch
      var f: IFailure => do
        throw new LoadError("cannot load", f);
      end
    end;
  end Load;

  public static method Main()
    try
      _ := Program.Load();
    catch
      var ex: LoadError => Console.WriteLine(ex.CauseChain.Count)
    end;
  end Main;
end Program;
