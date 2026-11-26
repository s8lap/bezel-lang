//! case: l9_6_9985
//! doc: stdlib
//! section: 9.6
//! title: a user class may declare a writable IsAscii property and a writable char indexer
//! rule: public pure readonly property IsAscii: bool;
//! cites: 9.6, 23.3, 23.4
//! expect: run
//! stdout: True
//! notes: Harvested from the #9402 review (r43-rev-m174-9402, lane twins w02/w03). Admitting twin of
//!   l9_6_9980/9981: the read-only status belongs to String's declaration, not to the member names, so a
//!   user type that declares setters is assignable. Both assignments are observed through the printed
//!   read-back.
module Conf;

public class Flags
  private _a: bool := false;
  private _c: char := 'a';

  public property IsAscii: bool
    get => _a;
    set => _a := value;
  end IsAscii;

  public property [i: int]: char
    get => _c;
    set => _c := value;
  end;
end Flags;

public class Program
  public static method Main(): int
    var f := new Flags();
    f.IsAscii := true;
    f[0] := 'z';
    Console.WriteLine(f.IsAscii and f[0] = 'z');
    return 0;
  end Main;
end Program;
