#include "formula.h"
#include "trace.h"
#include <mpfr.h>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <complex>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace {
enum Var { C, K, A, B, I, Z, N, Prev, Vars };
enum class Op { input, literal, plus, minus, neg, mul, div, re, im, abs, conj, fold };
struct Node {
    Op op=Op::input;
    int x=0, y=0;
    bool real=false;
    double value=0;
    std::string text;
};
struct Linear {
    int begin=0,end=0,out=0;
};
// A topologically ordered, straight-line program. Powers are expanded into
// products with reused slots. No control flow or host language evaluation.
struct Program {
    std::vector<Node> nodes=std::vector<Node>(Vars);
    Linear initial,update,lhs,rhs;
    bool less=false,equal=false;
    int radius=-1; // constant threshold in the common abs(z)>R case
    int quadratic=-1; // offset slot for (optionally folded/conjugated z)^2 + offset
    Op transform=Op::input;

    explicit Program(const Formula&);
    bool test(int order) const { return order==0 ? equal : (less ? order<0 : order>0); }
};
bool space(char ch) {return ch==' ' || ch=='\t' || ch=='\r' || ch=='\n';}
bool digit(char ch) {return ch>='0' && ch<='9';}
bool letter(char ch) {return ch>='a' && ch<='z';}

class Parser {
    std::vector<Node>& nodes;
    std::string_view src;
    const char* field;
    int topVar;
    size_t i=0,first=0;
    char peek() const {return i<src.size()?src[i]:'\0';}
    void spaces() {while(space(peek()))++i;}
    bool take(char c) {spaces(); if(peek()!=c)return false; ++i;return true;}
    [[noreturn]] void fail(const char* msg) const {
        throw std::invalid_argument(std::string(field)+", позиция "+std::to_string(i+1)+". "+msg);
    }
    int emit(Op op,int x=0,int y=0,bool real=false) {
        if(nodes.size()-first>=128)fail("Слишком сложное выражение (больше 128 операций или чисел).");
        nodes.push_back({op,x,y,real});
        return int(nodes.size())-1;
    }
    int number(std::string_view text) {
        double value=0;
        auto end=text.data()+text.size();
        auto result=std::from_chars(text.data(),end,value);
        if(result.ec!=std::errc{} || result.ptr!=end || !std::isfinite(value))
            fail("Проверьте число и его порядок.");
        int idx=emit(Op::literal,0,0,true);
        nodes[idx].value=value;
        nodes[idx].text=text;
        return idx;
    }
    int binary(Op op,int x,int y) {return emit(op,x,y,nodes[x].real&&nodes[y].real);}
    int atom(int depth) {
        if(take('(')) {
            int x=sum(depth+1);
            if(!take(')'))fail("Ожидается закрывающая скобка.");
            return x;
        }
        size_t begin=i;
        if(digit(peek())||peek()=='.') {
            while(digit(peek()))++i;
            if(peek()=='.'){++i;while(digit(peek()))++i;}
            if(peek()=='e'||peek()=='E'){
                ++i;
                if(peek()=='+'||peek()=='-')++i;
                while(digit(peek()))++i;
            }
            return number(src.substr(begin,i-begin));
        }
        if(!letter(peek()))fail("Ожидается число, переменная, функция или скобка.");
        while(letter(peek()))++i;
        auto word=src.substr(begin,i-begin);
        static constexpr const char* vars[]={"c","k","a","b","i","z","n","zprev"};
        for(int j=0;j<Vars;++j) if(word==vars[j]){
            if(j>topVar){i=begin;fail("Здесь эта переменная недоступна.");}
            return j;
        }
        Op f;
        if(word=="abs")f=Op::abs;
        else if(word=="re")f=Op::re;
        else if(word=="im")f=Op::im;
        else if(word=="conj")f=Op::conj;
        else if(word=="fold")f=Op::fold;
        else {i=begin;fail("Неизвестная переменная или функция.");}
        if(!take('('))fail("После имени функции нужны скобки.");
        int x=sum(depth+1);
        if(!take(')'))fail("Ожидается закрывающая скобка.");
        return emit(f,x,0,nodes[x].real||f==Op::abs||f==Op::re||f==Op::im);
    }
    int unary(int depth) {
        if(depth>32)fail("Слишком большая вложенность (максимум 32).");
        if(take('+'))return unary(depth+1);
        if(take('-')){
            int x=unary(depth+1);
            return emit(Op::neg,x,0,nodes[x].real);
        }
        int x=atom(depth);
        if(!take('^'))return x;
        spaces();
        if(!digit(peek()))fail("Показатель степени должен быть целым числом от 0 до 12.");
        unsigned p=0;
        while(digit(peek())) {
            p=10*p+unsigned(peek()-'0');
            if(p>12)fail("Максимальная степень — 12.");
            ++i;
        }
        if(p==0)return number("1");
        int result=-1;
        while(p) {
            if(p&1)result=result<0 ? x : binary(Op::mul,result,x);
            p>>=1;
            if(p)x=binary(Op::mul,x,x);
        }
        return result;
    }
    int term(int depth) {
        int x=unary(depth);
        for(;;) {
            if(take('*'))x=binary(Op::mul,x,unary(depth));
            else if(take('/'))x=binary(Op::div,x,unary(depth));
            else return x;
        }
    }
    int sum(int depth) {
        int x=term(depth);
        for(;;) {
            if(take('+'))x=binary(Op::plus,x,term(depth));
            else if(take('-'))x=binary(Op::minus,x,term(depth));
            else return x;
        }
    }
    Linear expression(bool real) {
        int start=int(nodes.size()), result=sum(0);
        if(real&&!nodes[result].real)fail("Сравнивать можно действительные числа. Используйте abs, re или im.");
        return {start,int(nodes.size()),result};
    }
    void finish() {
        spaces();
        if(i!=src.size())fail("Лишний символ. Пишите умножение через * и десятичные дроби через точку.");
    }
public:
    Parser(std::vector<Node>& nodes,std::string_view src,const char* field,int topVar)
        :nodes(nodes),src(src),field(field),topVar(topVar),first(nodes.size()) {
        if(src.size()>512)fail("Максимальная длина выражения — 512 символов.");
    }
    Linear parse() {
        auto result=expression(false);finish();return result;
    }
    void stop(Program& p) {
        p.lhs=expression(true);
        p.less=take('<');
        if(!p.less&&!take('>'))fail("Нужно сравнение <, <=, > или >=.");
        if(peek()=='='){p.equal=true;++i;}
        p.rhs=expression(true);
        finish();
    }
};

Program::Program(const Formula& f) {
    if(!std::isfinite(f.a)||!std::isfinite(f.b))throw std::invalid_argument("Параметры a и b должны быть конечными числами.");
    nodes[A].real=nodes[B].real=nodes[N].real=true;
    initial=Parser(nodes,f.initial,"Начальное значение",I).parse();
    update=Parser(nodes,f.step,"Следующий шаг",N).parse();
    Parser(nodes,f.stop,"Условие остановки",Prev).stop(*this);
    const auto& l=nodes[lhs.out];
    const auto& r=nodes[rhs.out];
    if(!less && l.op==Op::abs && l.x==Z && r.op==Op::literal &&
       r.value>1 && r.value<1e100 && lhs.end-lhs.begin==1 && rhs.end-rhs.begin==1)
        radius=rhs.out;
    const auto& root=nodes[update.out];
    if(root.op!=Op::plus || radius<0) return;
    int s=root.x,constant=root.y;
    if(constant!=K && constant!=C) std::swap(s,constant);
    const auto& sq=nodes[s];
    if((constant!=K&&constant!=C)||sq.op!=Op::mul||sq.x!=sq.y)return;
    const auto& base=nodes[sq.x];
    if(sq.x!=Z && !((base.op==Op::fold||base.op==Op::conj)&&base.x==Z))return;
    if(update.end-update.begin!=(sq.x==Z?2:3))return;
    quadratic=constant;
    transform=base.op;
}

Pixel invalid(){return {UINT32_MAX,0};}
Pixel stopped(int n,double radius) {
    double value=n;
    if(radius>1&&std::isfinite(radius)) value=n+1-std::log2(std::log2(radius));
    return {uint32_t(n),float(value)};
}
// Match project validation, even for subnormal values that std::stod may
// reject with ERANGE. This conversion is used for routing and FP64 only.
double approximate(const std::string& text) {
    double x=0;
    auto end=text.data()+text.size();
    auto got=std::from_chars(text.data(),end,x);
    if(got.ec!=std::errc{} || got.ptr!=end || !std::isfinite(x))
        throw std::invalid_argument("Координаты вне диапазона режима формул.");
    return x;
}
} // namespace

std::string formulaError(const Formula& f) {
    try {Program checked(f);return {};}
    catch(const std::invalid_argument& e){return e.what();}
}

bool mandelbrot(const Formula& f) {
    auto match=[](std::string_view a,std::string_view b){
        size_t j=0;
        for(char ch:a)if(!space(ch)) {
            if(j>=b.size() || b[j++]!=ch)return false;
        }
        return j==b.size();
    };
    return match(f.initial,"0")&&match(f.step,"z^2+c")&&match(f.stop,"abs(z)>16");
}

bool formulaDeep(const View& v) {
    return approximate(v.width)<1e-7*std::max({1.,std::abs(approximate(v.re)),std::abs(approximate(v.im))});
}

namespace {
struct DoubleCalc {
    using Complex=std::complex<double>;
    std::vector<Complex> val;
    const Program& p;
    double re,im,step,yFactor;
    static bool finite(Complex z) {
        return std::isfinite(z.real())&&std::isfinite(z.imag());
    }
    DoubleCalc(const View& v,const Program& prg,int w,double scaleY):val(prg.nodes.size()),p(prg),yFactor(scaleY) {
        val[A]=v.formula.a;val[B]=v.formula.b;
        val[K]={v.formula.a,v.formula.b};
        val[I]={0,1};
        for(size_t j=Vars;j<val.size();++j)val[j]=p.nodes[j].value;
        re=approximate(v.re);im=approximate(v.im);step=approximate(v.width)/(2*w);
    }
    bool run(Linear expr) {
        for(int j=expr.begin;j<expr.end;++j) {
            auto& node=p.nodes[j];
            Complex& d=val[j];
            auto x=val[node.x], y=val[node.y];
            switch(node.op) {
            case Op::plus: d=x+y;break;
            case Op::minus:d=x-y;break;
            case Op::neg:d=-x;break;
            case Op::mul:d=x*y;break;
            case Op::div:if(y==Complex{})return false;d=x/y;break;
            case Op::re: d=x.real();break;
            case Op::im: d=x.imag();break;
            case Op::abs:d=std::abs(x);break;
            case Op::conj:d=std::conj(x);break;
            case Op::fold:d={std::abs(x.real()),std::abs(x.imag())};break;
            default:continue;
            }
            if(!finite(d))return false;
        }
        return true;
    }
    Pixel quadratic(Complex z,int limit) {
        auto k=val[p.quadratic];
        double a=z.real(), b=z.imag();
        double bound=std::norm(val[p.radius]);
        // Specialise the common kernels. Periodic trajectories can stop if
        // their state repeats exactly (not applicable when the rule uses n).
        double oldA=a,oldB=b;
        for(int n=1;n<=limit;++n) {
            double re=a*a-b*b, im=2*(a*b);
            if(p.transform==Op::fold)im=std::abs(im);
            else if(p.transform==Op::conj)im=-im;
            a=re+k.real(); b=im+k.imag();
            double r=a*a+b*b;
            if(!std::isfinite(r))return finite({a,b})?stopped(n,std::hypot(a,b)):invalid();
            if(r>bound || (p.equal&&r==bound))return stopped(n,std::sqrt(r));
            if(a==oldA && b==oldB)return {};
            if(!(n&(n-1))) {oldA=a;oldB=b;}
        }
        return {};
    }
    Pixel pixel(int dx,int dy,int limit,const std::atomic<bool>& quit) {
        val[C]={re+step*dx,im+step*(dy*yFactor)};
        if(!run(p.initial))return invalid();
        val[Z]=val[p.initial.out];
        if(p.quadratic>=0)return quadratic(val[Z],limit);
        for(int n=1;n<=limit;++n) {
            if(n%64==0&&quit.load(std::memory_order_relaxed))return {};
            val[N]=n;
            if(!run(p.update))return invalid();
            val[Prev]=val[Z];val[Z]=val[p.update.out];
            if(p.radius>=0) {
                double r=std::norm(val[Z]),bound=std::norm(val[p.radius]);
                if(r>bound || (p.equal&&r==bound))return stopped(n,std::abs(val[Z]));
            } else {
                if(!run(p.lhs)||!run(p.rhs))return invalid();
                double x=val[p.lhs.out].real(),y=val[p.rhs.out].real();
                if(p.test((x>y)-(x<y)))return stopped(n,0.);
            }
        }
        return {};
    }
};

constexpr auto rnd=MPFR_RNDN;
constexpr int calcBits=768;
struct Real {
    mpfr_t num;
    Real(){ mpfr_init2(num,calcBits);zero(); }
    ~Real(){ mpfr_clear(num); }
    Real(const Real&)=delete;
    Real& operator=(const Real& r){mpfr_set(num,r.num,rnd);return *this;}
    operator mpfr_ptr() {return num;}
    void zero(){mpfr_set_zero(num,1);}
    void parse(const std::string& text) {
        if(mpfr_set_str(num,text.c_str(),10,rnd)||!mpfr_number_p(num))
            throw std::invalid_argument("Ошибка чтения числа в формуле.");
    }
    void decimal(double x) {
        // Match the user's decimal input rather than injecting the residual
        // binary64 error into e.g. the parameter of a deep Julia set.
        char s[64];
        auto r=std::to_chars(s,s+64,x);
        parse(std::string(s,r.ptr));
    }
};

// Locale-independent compact decimals. Keep nine guard digits for display.
// For c, add the remaining digits only when needed for faithful replay.
std::string asText(const Real& value,int digits=222) {
    if(mpfr_zero_p(value.num))return "0";
    mpfr_exp_t exp;
    char buf[256]; // 768 bits require at most 233 significant digits in base 10
    mpfr_get_str(buf,&exp,10,digits,value.num,rnd);
    bool minus=buf[0]=='-';
    std::string s(buf+minus);
    while(s.back()=='0')s.pop_back();
    if(exp<-5 || exp>16) {
        if(s.size()>1)s.insert(1,1,'.');
        s+="e"+std::to_string(exp-1);
    } else if(exp<=0) {
        s="0."+std::string(-exp,'0')+s;
    } else if(size_t(exp)>=s.size()) {
        s.append(exp-s.size(),'0');
    } else s.insert(exp,1,'.');
    return minus?"-"+s:s;
}
std::string exactText(const Real& value) {
    auto s=asText(value);
    Real readback;
    readback.parse(s);
    return mpfr_equal_p(value.num,readback.num)?s:asText(value,0);
}
void readCoordinate(Real& value,const std::string& s) {
    auto fail=[](){throw std::invalid_argument("Введите десятичное число. Примеры — -0.75 или 1e-24.");};
    if(s.empty()||s.size()>256)fail();
    size_t pos=0;
    auto sign=[&]{if(s[pos]=='+'||s[pos]=='-')++pos;};
    bool nonzero=false;
    auto digits=[&]{
        size_t first=pos;
        while(digit(s[pos]))if(s[pos++]!='0')nonzero=true;
        return pos-first;
    };
    sign();
    size_t count=digits();
    if(s[pos]=='.'){++pos;count+=digits();}
    if(!count)fail();
    if(s[pos]=='e'||s[pos]=='E'){
        ++pos;sign();
        if(!digit(s[pos]))fail();
        while(digit(s[pos]))++pos;
    }
    if(pos!=s.size())fail();
    value.parse(s);
    if(nonzero&&mpfr_zero_p(value.num))fail();
}
struct BigCalc {
    struct Complex { Real re,im; };
    std::vector<Complex> val;
    const Program& p;
    Real re,im,step,stepY,t,u,r,bound;
    BigCalc(const Formula& f,const Program& prg):val(prg.nodes.size()),p(prg) {
        val[A].re.decimal(f.a);val[B].re.decimal(f.b);
        val[K].re=val[A].re;val[K].im=val[B].re;
        mpfr_set_ui(val[I].im,1,rnd);
        for(size_t j=Vars;j<val.size();++j)if(p.nodes[j].op==Op::literal)
            val[j].re.parse(p.nodes[j].text);
        if(p.radius>=0)mpfr_sqr(bound,val[p.radius].re,rnd);
    }
    BigCalc(const View& v,const Program& prg,int w,double yFactor):BigCalc(v.formula,prg) {
        re.parse(v.re);im.parse(v.im);step.parse(v.width);
        mpfr_div_ui(step,step,2UL*w,rnd);
        mpfr_mul_d(stepY,step,yFactor,rnd);
    }
    void norm(Complex& z) {
        mpfr_sqr(t,z.re,rnd);
        mpfr_sqr(u,z.im,rnd);
        mpfr_add(r,t,u,rnd);
    }
    bool run(Linear expr) {
        for(int j=expr.begin;j<expr.end;++j) {
            auto& node=p.nodes[j];
            auto& d=val[j];auto& x=val[node.x];auto& y=val[node.y];
            switch(node.op) {
            case Op::plus:mpfr_add(d.re,x.re,y.re,rnd);mpfr_add(d.im,x.im,y.im,rnd);break;
            case Op::minus:mpfr_sub(d.re,x.re,y.re,rnd);mpfr_sub(d.im,x.im,y.im,rnd);break;
            case Op::neg:mpfr_neg(d.re,x.re,rnd);mpfr_neg(d.im,x.im,rnd);break;
            case Op::mul:
                mpfr_mul(t,x.re,y.re,rnd);mpfr_mul(u,x.im,y.im,rnd);mpfr_sub(d.re,t,u,rnd);
                mpfr_mul(t,x.im,y.re,rnd);
                if(node.x==node.y)mpfr_mul_2ui(d.im,t,1,rnd);
                else {mpfr_mul(u,x.re,y.im,rnd);mpfr_add(d.im,t,u,rnd);}
                break;
            case Op::div:
                norm(y);
                if(mpfr_zero_p(r.num))return false;
                mpfr_mul(t,x.re,y.re,rnd);mpfr_mul(u,x.im,y.im,rnd);mpfr_add(t,t,u,rnd);
                mpfr_div(d.re,t,r,rnd);
                mpfr_mul(t,x.im,y.re,rnd);mpfr_mul(u,x.re,y.im,rnd);mpfr_sub(t,t,u,rnd);
                mpfr_div(d.im,t,r,rnd);
                break;
            // These slots always contain a real result; their imaginary
            // part was initialized to zero and is never overwritten.
            case Op::re:d.re=x.re;break;
            case Op::im:d.re=x.im;break;
            case Op::abs:mpfr_hypot(d.re,x.re,x.im,rnd);break;
            case Op::conj:d.re=x.re;mpfr_neg(d.im,x.im,rnd);break;
            case Op::fold:mpfr_abs(d.re.num,x.re.num,rnd);mpfr_abs(d.im.num,x.im.num,rnd);break;
            default:continue;
            }
            if(!mpfr_number_p(d.re.num)||!mpfr_number_p(d.im.num))return false;
        }
        return true;
    }
    void position(int dx,int dy) {
        auto& c=val[C];
        mpfr_mul_si(t,step,dx,rnd);mpfr_add(c.re,re,t,rnd);
        mpfr_mul_si(t,stepY,dy,rnd);mpfr_add(c.im,im,t,rnd);
    }
    template<typename Record>
    Pixel iterate(int limit,const std::atomic<bool>& quit,Record record) {
        auto& z=val[Z];
        if(!run(p.initial))return invalid();
        z=val[p.initial.out];
        if(!record(z))return invalid();
        for(int n=1;n<=limit;++n) {
            if(quit.load(std::memory_order_relaxed))return {};
            mpfr_set_ui(val[N].re,n,rnd);
            if(!run(p.update))return invalid();
            val[Prev]=z;z=val[p.update.out];
            bool stop;
            if(p.radius>=0) {
                norm(z);
                stop=p.test(mpfr_cmp(r.num,bound.num));
            } else {
                if(!run(p.lhs)||!run(p.rhs))return invalid();
                stop=p.test(mpfr_cmp(val[p.lhs.out].re.num,val[p.rhs.out].re.num));
            }
            if(!record(z))return invalid();
            if(stop) {
                if(p.radius<0)return stopped(n,0.);
                mpfr_sqrt(t,r,rnd);
                return stopped(n,mpfr_get_d(t,rnd));
            }
        }
        return {};
    }
    Pixel pixel(int dx,int dy,int limit,const std::atomic<bool>& quit) {
        position(dx,dy);
        return iterate(limit,quit,[](const Complex&){return true;});
    }
    Trace trace(int limit) {
        Trace path;
        path.bits=calcBits;
        path.re=exactText(val[C].re);path.im=exactText(val[C].im);
        path.points.reserve(limit+1);
        Real magnitude;
        auto result=iterate(limit,std::atomic<bool>(false),[&](const Complex& z) {
            mpfr_hypot(magnitude,z.re.num,z.im.num,rnd);
            if(!mpfr_number_p(magnitude.num))return false;
            path.points.push_back({asText(z.re),asText(z.im),asText(magnitude)});
            return true;
        });
        if(result.iter==UINT32_MAX)path.end=TraceEnd::Invalid;
        else if(result.iter)path.end=TraceEnd::Stop;
        return path;
    }
};
void checkTrace(const View& v) {
    if(v.carpet)throw std::invalid_argument("Для показа орбиты выберите формулу.");
    if(v.limit<1||v.limit>4096)throw std::invalid_argument("Нужно от 1 до 4096 итераций.");
}
} // namespace

Trace tracePixel(const View& v,int w,int h,int x,int y) {
    checkTrace(v);
    if(x<0||y<0||x>=w||y>=h)throw std::invalid_argument("Выберите точку внутри кадра.");
    Program p(v.formula);
    BigCalc calc(v,p,w,1.);
    if(mpfr_sgn(calc.step.num)<=0)throw std::invalid_argument("Ширина кадра должна быть положительной.");
    calc.position(x-(w-1-x),h-1-y-y);
    return calc.trace(v.limit);
}

Trace tracePoint(const View& v,const std::string& re,const std::string& im) {
    checkTrace(v);
    Program p(v.formula);
    BigCalc calc(v.formula,p);
    readCoordinate(calc.val[C].re,re);
    readCoordinate(calc.val[C].im,im);
    return calc.trace(v.limit);
}

Frame formulaRender(const View& v,int w,int h,const std::function<bool()>& cancel) {
    return formulaBand(v,w,h,0,h,cancel);
}

Frame formulaBand(const View& v,int w,int h,int firstRow,int rows,const std::function<bool()>& cancel,double yFactor) {
    if(w<1||h<1||firstRow<0||rows<1||rows>h-firstRow||
       !std::isfinite(yFactor)||yFactor<=0||
       size_t(w)*size_t(rows)>64000000||v.limit<1||v.limit>4096)
        throw std::invalid_argument("Недопустимый размер кадра или число итераций.");
    if(cancel&&cancel())return {};
    Program p(v.formula);
    size_t count=size_t(w)*rows;
    Frame frame{std::vector<Pixel>(count),0.};
    bool deep=formulaDeep(v);
    // Short independent blocks keep sparse, expensive boundaries balanced.
    // Only the calling thread invokes the cancellation callback.
    size_t batch=deep?4:64;
    std::atomic<size_t> index{0};
    std::atomic<bool> quit{false};
    std::mutex mutex;
    std::condition_variable finish;
    size_t jobs=std::min<size_t>(std::clamp(std::thread::hardware_concurrency()/2,1u,8u),(count+batch-1)/batch);
    size_t completed=0;
    std::exception_ptr failure;
    auto blocks=[&](auto& calc) {
        while(!quit.load(std::memory_order_relaxed)) {
            size_t start=index.fetch_add(batch,std::memory_order_relaxed);
            if(start>=count)return;
            for(size_t j=start;j<std::min(start+batch,count);++j) {
                if(quit.load(std::memory_order_relaxed))return;
                int y=firstRow+int(j/w);
                int dx=2*int(j%w)+1-w,dy=h-1-y-y;
                frame.pixels[j]=calc.pixel(dx,dy,v.limit,quit);
            }
        }
    };
    std::vector<std::jthread> tasks;
    try {
        for(size_t j=0;j<jobs;++j)tasks.emplace_back([&]{
            try {
                if(deep){BigCalc calc(v,p,w,yFactor);blocks(calc);}
                else {DoubleCalc calc(v,p,w,yFactor);blocks(calc);}
            } catch(...) {
                std::lock_guard l(mutex);failure=std::current_exception();quit=true;
            }
            if(deep)mpfr_free_cache2(MPFR_FREE_LOCAL_CACHE);
            std::lock_guard l(mutex);
            if(++completed==jobs)finish.notify_one();
        });
        std::unique_lock lock(mutex);
        while(completed<jobs) {
            if(cancel&&cancel())quit=true;
            finish.wait_for(lock,std::chrono::milliseconds(8));
        }
    } catch(...) {quit=true;throw;}
    if(failure)std::rethrow_exception(failure);
    if(quit || (cancel&&cancel()))return {};
    return frame;
}
