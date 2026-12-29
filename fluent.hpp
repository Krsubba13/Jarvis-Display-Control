// Координаты интерактивных областей общие для отрисовки и обработки мыши.
// Состояние наведения живёт только в UI, диспетчеры оборудования его не видят.
using Link=display::Link;
enum class Sheet { none,devices,light,audio,step,input,search,manual };
Sheet sheet=Sheet::none;
int cursorX=-1,cursorY=-1,pressX=-1,pressY=-1,firstRow=0,focusRow=-1;

float tabPosition=0,tabFrom=0;
ULONGLONG transition=0;
constexpr int offset=48;
Color blend(Color a,Color b,int amount) {
    auto part=[&](int x,int y){return BYTE((x*(100-amount)+y*amount)/100);};
    return Color(255,part(a.GetR(),b.GetR()),part(a.GetG(),b.GetG()),part(a.GetB(),b.GetB()));
}
bool inside(int x,int y,int w,int h,int mx,int my) {
    return mx>=x && mx<x+w && my>=y && my<y+h;
}
bool hover(int x,int y,int w,int h) {return inside(x,y,w,h,cursorX,cursorY);}
bool pressed(int x,int y,int w,int h) {return hover(x,y,w,h) && inside(x,y,w,h,pressX,pressY);}
Color interactive(Color base,int x,int y,int w,int h) {
    return blend(base,accent,pressed(x,y,w,h)?19:hover(x,y,w,h)?9:0);
}
void card(Graphics& g,int x,int y,int w,int h,bool live=false,int radius=14) {
    radius=std::min(h/2,radius+6);
    // Полупрозрачные слои дают мягкую тень без размытия всего окна.
    box(g,x-1,y+2,w+2,h+2,radius+1,Color(dark?24:7,0,9,24));
    box(g,x,y+1,w,h+1,radius,Color(dark?32:10,0,9,24));
    box(g,x,y,w,h,radius,blend(surface,line,52));
    box(g,x+1,y+1,w-2,h-2,radius-1,live?interactive(surface,x,y,w,h):surface);
}
void symbol(Graphics& g,const Text& code,int x,int y,int w,int h,Color color,int size=17) {
    if(code==L"\xE7F5") {
        // Контур телевизора с раздельными ножками отличает его от монитора
        // даже на версиях системного шрифта с другим набором пиктограмм.
        int cx=x+w/2,cy=y+h/2;
        Pen stroke(color,1.5f);
        g.DrawRectangle(&stroke,cx-10,cy-7,20,13);
        g.DrawLine(&stroke,cx-6,cy+6,cx-9,cy+9);
        g.DrawLine(&stroke,cx+6,cy+6,cx+9,cy+9);
        return;
    }
    label(g,code,x,y,w,h,color,size,false,true,true);
}
Color linkColor(Link status) {
    switch(status) {
    case Link::online:return Color(dark?0xff54d891:0xff108549);
    case Link::pending:return Color(dark?0xffffc95c:0xffac7000);
    case Link::error:return Color(dark?0xffff747b:0xffc52c3b);
    default:return Color(dark?0xff929baa:0xff778396);
    }
}
Text linkText(Link status) {
    switch(status) {
    case Link::online:return L"Подключено";
    case Link::pending:return L"Подключение…";
    case Link::error:return L"Ошибка связи";
    default:return L"Недоступно";
    }
}
void dot(Graphics& g,int x,int y,Link status) {
    auto c=linkColor(status);
    box(g,x-3,y-3,14,14,7,Color(33,c.GetR(),c.GetG(),c.GetB()));
    box(g,x,y,8,8,4,c);
}
void beginTransition() {
    tabFrom=tabPosition;
    transition=GetTickCount64();
    if(animate) SetTimer(window,9,16,nullptr);
    else tabPosition=settingsPage?1.f:0.f;
    InvalidateRect(window,nullptr,FALSE);
}
void updateTransition() {
    float t=std::min(1.f,float(GetTickCount64()-transition)/165.f);
    float easing=1.f-(1.f-t)*(1.f-t)*(1.f-t);
    tabPosition=tabFrom+((settingsPage?1.f:0.f)-tabFrom)*easing;
    if(t>=1) KillTimer(window,9);
    InvalidateRect(window,nullptr,FALSE);
}
void tabs(Graphics& g) {
    // Капсула навигации и инверсная активная вкладка повторяют
    // принцип Jarvis Island. Переход перемещает единую подложку.
    box(g,18,79,356,40,20,blend(background,line,35));
    int left=21+int(117*tabPosition),w=114+int(117*tabPosition);
    box(g,left,82,w,34,17,ink);
    Color first=settingsPage?(hover(21,82,114,34)?accent:ink):background;
    Color second=!settingsPage?(hover(138,82,231,34)?accent:ink):background;
    symbol(g,L"\xE9D9",31,82,25,34,first,14);
    label(g,L"Панель",60,82,74,34,first,14,true);
    symbol(g,L"\xE713",147,82,26,34,second,15);
    label(g,L"Устройства и управление",177,82,190,34,second,14,true);
}
void toggle(Graphics& g,int y,bool on) {
    box(g,323,y,44,23,12,interactive(on?accent:line,18,y-8,356,39));
    box(g,on?346:326,y+3,17,17,9,on?surface:muted);
}
void button(Graphics& g,int x,int y,int w,int h,const Text& title,bool enabled=true) {
    box(g,x,y,w,h,h/2,enabled?interactive(tint,x,y,w,h):line);
    label(g,title,x,y,w,h,enabled?accent:muted,14,true,true);
}
void sliderRow(Graphics& g,int y,Text glyph,Text title,int value,bool enabled,bool held,bool remote=false) {
    const bool hot=enabled && hover(24,y+29,344,31);
    Color color=enabled?accent:muted;
    symbol(g,glyph,32,y,23,28,color,17);
    label(g,title,64,y,166,28,ink,15,true);
    if(remote) button(g,163,y,104,27,L"Пульт   ›");
    if(value>=0) label(g,std::to_wstring(value)+L" %",278,y,83,28,enabled?ink:muted,15,true,true);
    else label(g,L"Нет данных",272,y,90,28,muted,12,false,true);
    int h=hot||held?6:4,track=y+45;
    box(g,40,track-h/2,312,h,h/2,line);
    if(value<0) return;
    int length=std::clamp(value,0,100)*312/100;
    if(enabled && dark && length>0){
        LinearGradientBrush neon(Point(40,track),Point(352,track),accent,Color(0xffbd9aff));
        g.FillRectangle(&neon,40,track-h/2,length,h);
    }else box(g,40,track-h/2,length,h,h/2,color);
    int x=40+length,core=held?5:hot?8:6;
    box(g,x-11,track-9,22,22,11,Color(46,0,0,0));
    box(g,x-10,track-10,20,20,10,blend(surface,line,75));
    box(g,x-9,track-9,18,18,9,surface);
    box(g,x-core,track-core,core*2,core*2,core,color);
}
void refreshButton(Graphics& g,int y) {
    box(g,326,y+5,48,48,24,interactive(tint,326,y,48,58));
    symbol(g,L"\xE72C",326,y,48,58,accent,19);
}
void titleBar(Graphics& g,Link status,const Text& summary,bool power) {
    box(g,18,18,44,44,22,tint);
    symbol(g,L"\xE7F4",18,18,44,44,accent,23);
    label(g,L"Jarvis Display Control",74,11,267,32,ink,20,true);
    dot(g,77,52,status);
    label(g,summary,94,42,power?225:280,26,muted,13);
    if(power) {
        card(g,329,18,44,44,true,16);
        symbol(g,L"\xE7E8",329,18,44,44,accent,19);
    }
}
void footer(Graphics& g,bool enabled) {
    if(hover(18,511,356,36)) box(g,18,511,356,36,9,interactive(background,18,511,356,36));
    symbol(g,L"\xE7E8",20,511,26,36,muted,15);
    label(g,L"Запуск вместе с Windows",52,511,258,36,ink,14);
    toggle(g,517,enabled);
    box(g,22,550,348,1,1,line);
    if(hover(18,553,356,32)) box(g,18,553,356,32,9,interactive(background,18,553,356,32));
    label(g,L"Завершить приложение",18,553,356,32,hover(18,553,356,32)?ink:muted,13,true,true);
}
