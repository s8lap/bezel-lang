//! case: s28_9_4703
//! doc: spec
//! section: 28.9
//! title: a getter returning the property read of a generic holder through a hop is still a lend
//! rule: a getter never transfers a reclamation obligation to its reader
//! cites: 28.9, 28.6, 23.3
//! expect: run
//! stdout: s=1200
//! issue: 6447
module Conf;

public class Cursor: IEnumerator<int>
  private cur: int := 0;
  private hi: int;

  public constructor(hi: int)
    this.hi := hi;
  end constructor;

  public method MoveNext(): bool
    cur := cur + 1;
    return cur <= hi;
  end MoveNext;

  public property Current: int get => cur;
  end Current;
end Cursor;

public class Numbers: IEnumerable<int>
  private hi: int;

  public constructor(hi: int)
    this.hi := hi;
  end constructor;

  public method GetEnumerator(): IEnumerator<int> => new Cursor(hi);
end Numbers;

public class Holder<T>
  private owned _f: T;

  public constructor(owned f: T)
    _f := f;
  end constructor;

  public property Seq: T get => do
    var t := _f;
    return t;
  end;
  end Seq;
end Holder;

public class Wrap
  private owned _h: Holder<Numbers>;

  public constructor()
    _h := new Holder<Numbers>(new Numbers(3));
  end constructor;

  public property Seq: Numbers get => do
    var t := _h.Seq;
    return t;
  end;
  end Seq;
end Wrap;

public class Program
  public static method Main()
    var s := 0;
    for var i in 0..<200 do
      var w := new Wrap();
      for var x in w.Seq do
        s := s + x;
      end;
    end for;
    Console.WriteLine($"s={s}");
  end Main;
end Program;
