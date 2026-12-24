/*
===========================================================================

Daedalus GPL Source Code
Copyright (C) 2026 Daedalus contributors

This file is part of Daedalus, which is based on RBDOOM-3-BFG and the
Doom 3 BFG Edition GPL Source Code.

Daedalus is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Daedalus is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Daedalus.  If not, see <http://www.gnu.org/licenses/>.

===========================================================================
*/

#include "precompiled.h"
#pragma hdrstop

#if defined( DAEDALUS_EDITOR )

#include "EditorTheme.h"
#include "EditorIcons.h"
#include "EditorHelp.h"
#include "../../../libs/imgui/imgui_internal.h"

idCVar editor_lesson( "editor_lesson", "", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_NOCHEAT, "the lesson under way (a help page id), or empty" );

namespace DaedalusEditor
{
namespace Help
{

const char* WINDOW_HELP = ICON_HELP "  Help###Help";
void ( *showMe )( const char* target ) = NULL;
void ( *aboutNow )( idList<about_t>& about ) = NULL;

/*
===============================================================================

	Pages

===============================================================================
*/

struct step_t
{
	idStr		text;		// Markdown, without the check and show parts
	idStr		check;
	idStr		show;
};

struct page_t
{
	idStr			id;
	idStr			title;
	idStr			folder;
	int				order = 100;
	idStrList		aliases;
	bool			lesson = false;
	idStr			next;
	idStrList		lines;		// the body; a lesson step is "@@step <n>"
	idList<step_t>	steps;
	idStr			words;		// the text without its marks
	idStr			plain;		// the same in lower case, for search
};

static idList<page_t>	pages;
static bool				loaded = false;
static bool				visible = false;
static bool				focusRequest = false;
static idStr			current;			// "" = contents
static idStrList		history;
static char				searchText[128] = "";
static idDict			progress;			// lesson id -> the done steps, "0 2 3"
static bool				progressLoaded = false;
static int				completedTime = 0;	// when the lesson under way was finished
static bool				panelShown = false;	// the panel was drawn last frame

static const char* PROGRESS_FILE = "editor/lessons.txt";

static idStr TakeTag( idStr& line, const char* tag )
{
	const int start = line.Find( va( "{%s:", tag ), false );
	if( start < 0 )
	{
		return "";
	}
	const int end = line.Find( '}', start );
	if( end < 0 )
	{
		return "";
	}
	idStr value = line.Mid( start + idStr::Length( tag ) + 2, end - start - idStr::Length( tag ) - 2 );
	value.Strip( ' ' );
	line = line.Left( start ) + line.Right( line.Length() - end - 1 );
	line.StripTrailingWhitespace();
	return value;
}

static idStr PlainText( const char* text );

static void ParsePage( const char* id, const char* text, page_t& page )
{
	page.id = id;
	page.folder = "";
	const char* slash = strrchr( id, '/' );
	if( slash != NULL )
	{
		page.folder = idStr( id ).Left( ( int )( slash - id ) );
	}

	idStrList lines;
	idStr line;
	for( const char* c = text; ; c++ )
	{
		if( *c == '\n' || *c == '\0' )
		{
			line.StripTrailing( '\r' );
			lines.Append( line );
			line.Clear();
			if( *c == '\0' )
			{
				break;
			}
			continue;
		}
		line += *c;
	}

	bool inSettings = true;
	for( int i = 0; i < lines.Num(); i++ )
	{
		idStr l = lines[i];
		if( inSettings && l.Length() > 0 && l[0] == '@' )
		{
			idStr key = l.Right( l.Length() - 1 );
			idStr value;
			const int space = key.Find( ' ' );
			if( space > 0 )
			{
				value = key.Right( key.Length() - space - 1 );
				key = key.Left( space );
				value.Strip( ' ' );
			}
			if( key.Icmp( "order" ) == 0 )
			{
				page.order = atoi( value );
			}
			else if( key.Icmp( "alias" ) == 0 )
			{
				idStr word;
				for( int k = 0; k <= value.Length(); k++ )
				{
					if( k == value.Length() || value[k] == ' ' )
					{
						if( word.Length() > 0 )
						{
							page.aliases.Append( word );
						}
						word.Clear();
					}
					else
					{
						word += value[k];
					}
				}
			}
			else if( key.Icmp( "lesson" ) == 0 )
			{
				page.lesson = true;
			}
			else if( key.Icmp( "next" ) == 0 )
			{
				page.next = value;
			}
			continue;
		}
		if( l.Length() > 0 )
		{
			inSettings = false;
		}
		if( page.title.Length() == 0 && l.Cmpn( "# ", 2 ) == 0 )
		{
			page.title = l.Right( l.Length() - 2 );
			continue;
		}
		if( l.Cmpn( "- [ ]", 5 ) == 0 || l.Cmpn( "- [x]", 5 ) == 0 )
		{
			step_t& step = page.steps.Alloc();
			step.text = l.Right( l.Length() - 5 );
			step.check = TakeTag( step.text, "check" );
			step.show = TakeTag( step.text, "show" );
			step.text.StripLeading( ' ' );
			page.lines.Append( va( "@@step %d", page.steps.Num() - 1 ) );
			page.words += PlainText( step.text ) + " ";
			continue;
		}
		page.lines.Append( l );
		if( l.Cmpn( "![", 2 ) != 0 )
		{
			// headings end like sentences, so the words around them stay apart
			const char* start = l.c_str();
			while( *start == '#' || *start == '>' || *start == ' ' )
			{
				start++;
			}
			page.words += PlainText( start ) + ( l.Length() > 0 && l[0] == '#' ? ". " : " " );
		}
	}
	if( page.title.Length() == 0 )
	{
		page.title = slash != NULL ? slash + 1 : id;
	}
	page.words = page.title + ". " + page.words;
	page.plain = page.words;
	page.plain.ToLower();
}

static void Load()
{
	if( loaded )
	{
		return;
	}
	loaded = true;
	pages.Clear();
	idFileList* files = fileSystem->ListFilesTree( "editor/help", ".md", true );
	const int skip = idStr::Length( "editor/help/" );
	for( int i = 0; files != NULL && i < files->GetNumFiles(); i++ )
	{
		idStr id = files->GetFile( i );
		if( id.Length() <= skip )
		{
			continue;
		}
		id = id.Right( id.Length() - skip );
		id.StripFileExtension();
		void* buffer = NULL;
		const int length = fileSystem->ReadFile( files->GetFile( i ), &buffer );
		if( length < 0 || buffer == NULL )
		{
			continue;
		}
		idStr text;
		text.Append( ( const char* )buffer, length );
		fileSystem->FreeFile( buffer );

		// a project's page replaces the engine's with the same id
		int existing = -1;
		for( int k = 0; k < pages.Num(); k++ )
		{
			if( pages[k].id.Icmp( id ) == 0 )
			{
				existing = k;
			}
		}
		page_t& page = existing >= 0 ? pages[existing] : pages.Alloc();
		page = page_t();
		ParsePage( id, text, page );
	}
	if( files != NULL )
	{
		fileSystem->FreeFileList( files );
	}
}

void Reload()
{
	loaded = false;
	Load();
}

static page_t* FindPage( const char* id )
{
	Load();
	if( id == NULL || id[0] == '\0' )
	{
		return NULL;
	}
	for( int i = 0; i < pages.Num(); i++ )
	{
		if( pages[i].id.Icmp( id ) == 0 )
		{
			return &pages[i];
		}
	}
	for( int i = 0; i < pages.Num(); i++ )
	{
		for( int k = 0; k < pages[i].aliases.Num(); k++ )
		{
			if( pages[i].aliases[k].Icmp( id ) == 0 )
			{
				return &pages[i];
			}
		}
	}
	return NULL;
}

bool PageExists( const char* page )
{
	return FindPage( page ) != NULL;
}

void List( idList<entry_t>& entries )
{
	FindPage( "" );		// reads the pages if nothing has yet
	for( int i = 0; i < pages.Num(); i++ )
	{
		entry_t& e = entries.Alloc();
		e.id = pages[i].id;
		e.title = pages[i].title;
		e.plain = pages[i].plain;
		e.lesson = pages[i].lesson;
	}
}

bool& Visible()
{
	return visible;
}

/*
===============================================================================

	Lessons

===============================================================================
*/

static void LoadProgress()
{
	if( progressLoaded )
	{
		return;
	}
	progressLoaded = true;
	void* buffer = NULL;
	const int length = fileSystem->ReadFile( PROGRESS_FILE, &buffer );
	if( length <= 0 || buffer == NULL )
	{
		return;
	}
	idStr text;
	text.Append( ( const char* )buffer, length );
	fileSystem->FreeFile( buffer );
	idStr line;
	for( int i = 0; i <= text.Length(); i++ )
	{
		if( i == text.Length() || text[i] == '\n' )
		{
			const int colon = line.Find( ':' );
			if( colon > 0 )
			{
				idStr value = line.Right( line.Length() - colon - 1 );
				value.Strip( ' ' );
				progress.Set( line.Left( colon ), value );
			}
			line.Clear();
			continue;
		}
		if( text[i] != '\r' )
		{
			line += text[i];
		}
	}
}

static void SaveProgress()
{
	idStr text;
	for( int i = 0; i < progress.GetNumKeyVals(); i++ )
	{
		text += va( "%s: %s\n", progress.GetKeyVal( i )->GetKey().c_str(), progress.GetKeyVal( i )->GetValue().c_str() );
	}
	fileSystem->WriteFile( PROGRESS_FILE, text.c_str(), text.Length(), "fs_savepath" );
}

static bool StepDone( const page_t& lesson, int step )
{
	LoadProgress();
	const char* done = progress.GetString( lesson.id );
	idStr word;
	for( const char* c = done; ; c++ )
	{
		if( *c == ' ' || *c == '\0' )
		{
			if( word.Length() > 0 && atoi( word ) == step )
			{
				return true;
			}
			word.Clear();
			if( *c == '\0' )
			{
				return false;
			}
			continue;
		}
		word += *c;
	}
}

static int StepsDone( const page_t& lesson )
{
	int n = 0;
	for( int i = 0; i < lesson.steps.Num(); i++ )
	{
		n += StepDone( lesson, i ) ? 1 : 0;
	}
	return n;
}

static void SetStepDone( const page_t& lesson, int step )
{
	if( StepDone( lesson, step ) )
	{
		return;
	}
	idStr done = progress.GetString( lesson.id );
	done += va( done.Length() > 0 ? " %d" : "%d", step );
	progress.Set( lesson.id, done );
	SaveProgress();
}

static void ResetLesson( const page_t& lesson )
{
	LoadProgress();
	progress.Delete( lesson.id );
	SaveProgress();
}

static page_t* ActiveLesson()
{
	page_t* page = FindPage( editor_lesson.GetString() );
	return ( page != NULL && page->lesson ) ? page : NULL;
}

static int NextStep( const page_t& lesson )
{
	for( int i = 0; i < lesson.steps.Num(); i++ )
	{
		if( !StepDone( lesson, i ) )
		{
			return i;
		}
	}
	return -1;
}

void PrintLesson()
{
	Load();
	LoadProgress();
	page_t* lesson = ActiveLesson();
	if( lesson == NULL )
	{
		common->Printf( "lesson: none under way (editor_lesson)\n" );
		return;
	}
	common->Printf( "lesson %s: %s, %d of %d done\n", lesson->id.c_str(), lesson->title.c_str(), StepsDone( *lesson ), lesson->steps.Num() );
	for( int i = 0; i < lesson->steps.Num(); i++ )
	{
		const step_t& step = lesson->steps[i];
		idStr words = step.text;
		words.Replace( "**", "" );
		const int stop = words.Find( '.' );
		common->Printf( "lesson step %d %s: %s (%s)\n", i + 1, StepDone( *lesson, i ) ? "done" : "to do", stop > 0 ? words.Left( stop ).c_str() : words.c_str(), step.check.c_str() );
	}
}

void Event( const char* name )
{
	page_t* lesson = ActiveLesson();
	if( lesson == NULL || name == NULL )
	{
		return;
	}
	const bool wasComplete = NextStep( *lesson ) < 0;
	for( int i = 0; i < lesson->steps.Num(); i++ )
	{
		const step_t& step = lesson->steps[i];
		if( step.check.Length() > 0 && idStr::Icmpn( name, step.check, step.check.Length() ) == 0 && !StepDone( *lesson, i ) )
		{
			SetStepDone( *lesson, i );
		}
	}
	if( !wasComplete && NextStep( *lesson ) < 0 && lesson->steps.Num() > 0 )
	{
		completedTime = Sys_Milliseconds();
	}
}

/*
===============================================================================

	Showing Markdown

===============================================================================
*/

enum
{
	SPAN_BOLD	= BIT( 0 ),
	SPAN_CODE	= BIT( 1 ),
	SPAN_LINK	= BIT( 2 )
};

struct word_t
{
	idStr		text;
	int			style;
	idStr		link;
	bool		spaceAfter;
};

// splits a line into words, each with its style and whether a space follows it
static void ParseInline( const char* text, idList<word_t>& words )
{
	words.Clear();
	int style = 0;
	idStr link;
	idStr wordText;
	auto flush = [&]( bool space )
	{
		if( wordText.Length() > 0 )
		{
			word_t& w = words.Alloc();
			w.text = wordText;
			w.style = style;
			w.link = link;
			w.spaceAfter = space;
			wordText.Clear();
		}
		else if( space && words.Num() > 0 )
		{
			words[words.Num() - 1].spaceAfter = true;
		}
	};

	for( const char* c = text; *c != '\0'; c++ )
	{
		if( c[0] == '*' && c[1] == '*' && !( style & SPAN_CODE ) )
		{
			flush( false );
			style ^= SPAN_BOLD;
			c++;
			continue;
		}
		if( c[0] == '`' )
		{
			if( style & SPAN_CODE )
			{
				// a code span stays one piece, spaces and all
				word_t& w = words.Alloc();
				w.text = wordText;
				w.style = style;
				w.link = link;
				w.spaceAfter = false;
				wordText.Clear();
				style &= ~SPAN_CODE;
			}
			else
			{
				flush( false );
				style |= SPAN_CODE;
			}
			continue;
		}
		if( style & SPAN_CODE )
		{
			wordText += *c;
			continue;
		}
		if( c[0] == '[' && !( style & SPAN_LINK ) )
		{
			// [text](target)
			const char* close = strchr( c, ']' );
			if( close != NULL && close[1] == '(' && strchr( close, ')' ) != NULL )
			{
				const char* end = strchr( close, ')' );
				flush( false );
				link = idStr( close + 2 ).Left( ( int )( end - close - 2 ) );
				style |= SPAN_LINK;
				idStr inner = idStr( c + 1 ).Left( ( int )( close - c - 1 ) );
				idList<word_t> innerWords;
				ParseInline( inner, innerWords );
				for( int i = 0; i < innerWords.Num(); i++ )
				{
					innerWords[i].style |= SPAN_LINK | ( style & SPAN_BOLD );
					innerWords[i].link = link;
					words.Append( innerWords[i] );
				}
				style &= ~SPAN_LINK;
				link.Clear();
				c = end;
				continue;
			}
		}
		if( *c == ' ' )
		{
			flush( true );
			continue;
		}
		wordText += *c;
	}
	flush( false );
}

// the first sentence of a page, for a link's tip
static idStr FirstSentence( const page_t& page )
{
	const int start = page.title.Length() + 2;
	if( page.words.Length() <= start )
	{
		return "";
	}
	idStr text = page.words.Right( page.words.Length() - start );
	const int end = text.Find( ". " );
	if( end > 0 )
	{
		text = text.Left( end + 1 );
	}
	if( text.Length() > 220 )
	{
		text = text.Left( 217 ) + "...";
	}
	return text;
}

static void FollowLink( const char* link )
{
	if( idStr::Icmpn( link, "http://", 7 ) == 0 || idStr::Icmpn( link, "https://", 8 ) == 0 )
	{
		sys->OpenURL( link, false );
		return;
	}
	Open( link );
}

// lays words out across the panel, wrapping; returns nothing, advances the cursor
static void DrawWords( const idList<word_t>& words, ImFont* font, ImU32 color, float indent )
{
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const float left = origin.x + indent;
	const float right = origin.x + ImGui::GetContentRegionAvail().x;
	const float lineHeight = font->FontSize * 1.38f;
	ImFont* bold = UI::Font( UI::FONT_BOLD );
	const float space = font->CalcTextSizeA( font->FontSize, FLT_MAX, 0.0f, " " ).x;
	const float codePad = 4.0f * UI::Scale();
	const bool windowHovered = ImGui::IsWindowHovered();

	float x = left;
	float y = origin.y;
	for( int i = 0; i < words.Num(); i++ )
	{
		const word_t& w = words[i];
		ImFont* f = ( w.style & SPAN_BOLD ) ? bold : font;
		float width = f->CalcTextSizeA( font->FontSize, FLT_MAX, 0.0f, w.text.c_str() ).x;
		if( w.style & SPAN_CODE )
		{
			width += codePad * 2.0f;
		}
		// punctuation right after a word (no space between) stays with it
		const bool glued = i > 0 && !words[i - 1].spaceAfter;
		if( x + width > right && x > left && !glued )
		{
			x = left;
			y += lineHeight;
		}
		const ImVec2 min( x, y );
		const ImVec2 max( x + width, y + font->FontSize );
		ImU32 textColor = color;
		if( w.style & SPAN_CODE )
		{
			draw->AddRectFilled( ImVec2( min.x, min.y - 1.0f ), ImVec2( max.x, max.y + 2.0f ), UI::RaisedBg(), 4.0f * UI::Scale() );
			draw->AddText( f, font->FontSize, ImVec2( x + codePad, y ), color, w.text.c_str() );
		}
		else
		{
			if( w.style & SPAN_LINK )
			{
				const bool hovered = windowHovered && ImGui::IsMouseHoveringRect( min, ImVec2( max.x + ( w.spaceAfter ? space : 0.0f ), max.y + 2.0f ) );
				textColor = UI::AccentU32( hovered ? 1.0f : 0.85f );
				if( hovered )
				{
					draw->AddLine( ImVec2( min.x, max.y + 1.0f ), ImVec2( max.x, max.y + 1.0f ), textColor, 1.0f );
					ImGui::SetMouseCursor( ImGuiMouseCursor_Hand );
					const page_t* target = FindPage( w.link );
					if( target != NULL )
					{
						// where it goes, so it needn't be followed to find out
						ImGui::BeginTooltip();
						ImGui::PushTextWrapPos( 320.0f * UI::Scale() );
						ImGui::PushFont( UI::Font( UI::FONT_BOLD ) );
						ImGui::TextUnformatted( target->title );
						ImGui::PopFont();
						ImGui::TextUnformatted( FirstSentence( *target ) );
						ImGui::PopTextWrapPos();
						ImGui::EndTooltip();
					}
					if( ImGui::IsMouseClicked( ImGuiMouseButton_Left ) )
					{
						FollowLink( w.link );
					}
				}
			}
			draw->AddText( f, font->FontSize, min, textColor, w.text.c_str() );
		}
		x += width + ( w.spaceAfter ? space : 0.0f );
	}
	ImGui::SetCursorScreenPos( origin );
	ImGui::Dummy( ImVec2( right - origin.x, y + lineHeight - origin.y ) );
}

static void DrawInline( const char* text, ImFont* font, ImU32 color, float indent = 0.0f )
{
	idList<word_t> words;
	ParseInline( text, words );
	DrawWords( words, font, color, indent );
}

// the words of a line without Markdown marks, for short summaries
static idStr PlainText( const char* text )
{
	idList<word_t> words;
	ParseInline( text, words );
	idStr out;
	for( int i = 0; i < words.Num(); i++ )
	{
		out += words[i].text;
		if( words[i].spaceAfter )
		{
			out += " ";
		}
	}
	return out;
}

// "![what it shows](pictures/x.jpg)" on a line of its own
static bool ParsePicture( const char* line, idStr& caption, idStr& file )
{
	const char* close = strchr( line, ']' );
	if( idStr::Cmpn( line, "![", 2 ) != 0 || close == NULL || close[1] != '(' || strchr( close, ')' ) == NULL )
	{
		return false;
	}
	caption = idStr( line + 2 ).Left( ( int )( close - line - 2 ) );
	file = idStr( close + 2 ).Left( ( int )( strchr( close, ')' ) - close - 2 ) );
	return true;
}

static void DrawPicture( const char* caption, const char* file )
{
	idMaterial* mat = const_cast<idMaterial*>( declManager->FindMaterial( va( "editorpic/editor/help/%s", file ) ) );
	static_cast<idDecl*>( mat )->EnsureNotPurged();
	const int width = mat->GetImageWidth();
	const int height = mat->GetImageHeight();
	if( width > 0 && height > 0 )
	{
		const float across = Min( ImGui::GetContentRegionAvail().x, width * UI::Scale() );
		const ImVec2 size( across, across * height / width );
		const ImVec2 at = ImGui::GetCursorScreenPos();
		ImGui::Dummy( size );
		const ImVec2 end( at.x + size.x, at.y + size.y );
		ImGui::GetWindowDrawList()->AddImageRounded( ( ImTextureID )mat, at, end, ImVec2( 0, 0 ), ImVec2( 1, 1 ), IM_COL32_WHITE, 6.0f * UI::Scale() );
		ImGui::GetWindowDrawList()->AddRect( at, end, UI::RaisedBg(), 6.0f * UI::Scale() );
		const ImVec2 screen = ImGui::GetMainViewport()->Size;
		const float large = Min( width * UI::Scale(), Min( screen.x * 0.6f, screen.y * 0.7f * width / height ) );
		if( ImGui::IsItemHovered() && large > across * 1.2f )
		{
			ImGui::BeginTooltip();		// at its full size, as the panel's narrow
			ImGui::Image( ( ImTextureID )mat, ImVec2( large, large * height / width ) );
			ImGui::EndTooltip();
		}
	}
	if( caption[0] != '\0' )
	{
		DrawInline( caption, UI::Font( UI::FONT_SMALL ), ImGui::ColorConvertFloat4ToU32( UI::Muted() ) );
	}
	ImGui::Dummy( ImVec2( 0.0f, 4.0f * UI::Scale() ) );
}

static void DrawStep( const page_t& page, int index, bool isNext )
{
	const step_t& step = page.steps[index];
	const bool done = StepDone( page, index );
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const ImVec2 start = ImGui::GetCursorScreenPos();
	const float box = ImGui::GetFontSize();
	const float indent = box + 10.0f * UI::Scale();
	const ImVec2 center( start.x + box * 0.5f, start.y + box * 0.55f );
	if( done )
	{
		draw->AddCircleFilled( center, box * 0.5f, ImGui::ColorConvertFloat4ToU32( UI::Good() ) );
		ImFont* icons = UI::Font( UI::FONT_SMALL );
		const ImVec2 tick = icons->CalcTextSizeA( icons->FontSize, FLT_MAX, 0.0f, ICON_OK );
		draw->AddText( UI::Font( UI::FONT_BOLD ), UI::Font( UI::FONT_BOLD )->FontSize * 0.8f, ImVec2( center.x - tick.x * 0.5f, center.y - tick.y * 0.5f ), IM_COL32( 20, 20, 22, 255 ), ICON_OK );
	}
	else
	{
		draw->AddCircle( center, box * 0.5f - 1.0f, isNext ? UI::AccentU32() : ImGui::ColorConvertFloat4ToU32( UI::Muted() ), 0, 1.5f * UI::Scale() );
	}
	DrawInline( step.text, ImGui::GetFont(), ImGui::ColorConvertFloat4ToU32( done ? UI::Muted() : ImGui::GetStyleColorVec4( ImGuiCol_Text ) ), indent );
	if( !done && step.show.Length() > 0 && showMe != NULL )
	{
		ImGui::SetCursorPosX( ImGui::GetCursorPosX() + indent );
		ImGui::PushID( index );
		if( ImGui::SmallButton( ICON_EYE "  Show me" ) )
		{
			showMe( step.show );
		}
		ImGui::PopID();
	}
	ImGui::Dummy( ImVec2( 0.0f, 4.0f * UI::Scale() ) );
}

static void DrawBody( const page_t& page )
{
	const ImU32 textColor = ImGui::ColorConvertFloat4ToU32( ImGui::GetStyleColorVec4( ImGuiCol_Text ) );
	const int next = page.lesson ? NextStep( page ) : -1;
	idStr paragraph;
	auto flushParagraph = [&]()
	{
		if( paragraph.Length() > 0 )
		{
			DrawInline( paragraph, ImGui::GetFont(), textColor );
			ImGui::Dummy( ImVec2( 0.0f, 4.0f * UI::Scale() ) );
			paragraph.Clear();
		}
	};

	for( int i = 0; i < page.lines.Num(); i++ )
	{
		const idStr& line = page.lines[i];
		if( line.Length() == 0 )
		{
			flushParagraph();
			continue;
		}
		idStr caption, file;
		if( ParsePicture( line, caption, file ) )
		{
			flushParagraph();
			DrawPicture( caption, file );
			continue;
		}
		if( line.Cmpn( "@@step ", 7 ) == 0 )
		{
			flushParagraph();
			const int index = atoi( line.c_str() + 7 );
			DrawStep( page, index, index == next );
			continue;
		}
		if( line.Cmpn( "### ", 4 ) == 0 )
		{
			flushParagraph();
			ImGui::Dummy( ImVec2( 0.0f, 2.0f * UI::Scale() ) );
			UI::SectionLabel( line.c_str() + 4 );
			continue;
		}
		if( line.Cmpn( "## ", 3 ) == 0 || line.Cmpn( "# ", 2 ) == 0 )
		{
			flushParagraph();
			ImGui::Dummy( ImVec2( 0.0f, 6.0f * UI::Scale() ) );
			DrawInline( line.c_str() + ( line[1] == '#' ? 3 : 2 ), UI::Font( UI::FONT_BOLD ), UI::AccentU32() );
			continue;
		}
		if( line.Cmpn( "- ", 2 ) == 0 || line.Cmpn( "* ", 2 ) == 0 )
		{
			flushParagraph();
			const ImVec2 at = ImGui::GetCursorScreenPos();
			ImGui::GetWindowDrawList()->AddText( ImVec2( at.x + 4.0f * UI::Scale(), at.y ), UI::AccentU32(), "\xe2\x80\xa2" );
			DrawInline( line.c_str() + 2, ImGui::GetFont(), textColor, 16.0f * UI::Scale() );
			continue;
		}
		if( line[0] >= '0' && line[0] <= '9' && line.Find( ". " ) > 0 && line.Find( ". " ) < 4 )
		{
			flushParagraph();
			const int dot = line.Find( ". " );
			const ImVec2 at = ImGui::GetCursorScreenPos();
			ImGui::GetWindowDrawList()->AddText( UI::Font( UI::FONT_BOLD ), ImGui::GetFontSize(), at, UI::AccentU32(), line.Left( dot + 1 ).c_str() );
			DrawInline( line.c_str() + dot + 2, ImGui::GetFont(), textColor, 20.0f * UI::Scale() );
			continue;
		}
		if( line.Cmpn( "> ", 2 ) == 0 )
		{
			flushParagraph();
			// a callout: a tip set apart with an accent bar
			const ImVec2 top = ImGui::GetCursorScreenPos();
			DrawInline( line.c_str() + 2, ImGui::GetFont(), ImGui::ColorConvertFloat4ToU32( UI::Muted() ), 14.0f * UI::Scale() );
			const float bottom = ImGui::GetCursorScreenPos().y - ImGui::GetStyle().ItemSpacing.y;
			ImGui::GetWindowDrawList()->AddRectFilled( ImVec2( top.x + 2.0f * UI::Scale(), top.y ), ImVec2( top.x + 5.0f * UI::Scale(), bottom ), UI::AccentU32( 0.8f ), 2.0f );
			continue;
		}
		if( paragraph.Length() > 0 )
		{
			paragraph += " ";
		}
		paragraph += line;
	}
	flushParagraph();
}

/*
===============================================================================

	The Help panel

===============================================================================
*/

void Open( const char* page )
{
	Load();
	visible = true;
	focusRequest = true;
	const idStr target = ( page != NULL ) ? page : "";
	page_t* found = FindPage( target );
	const idStr id = found != NULL ? found->id : idStr( "" );
	if( id != current )
	{
		history.Append( current );
		current = id;
	}
	if( found != NULL && found->lesson && editor_lesson.GetString() != found->id )
	{
		editor_lesson.SetString( found->id );	// opening a lesson starts it
		completedTime = 0;
	}
	Event( "help.open" );
}

void OpenAboutNow()
{
	idList<about_t> about;
	if( aboutNow != NULL )
	{
		aboutNow( about );
	}
	Open( about.Num() > 0 ? about[0].page.c_str() : NULL );
}

struct folderName_t
{
	const char* folder;
	const char* title;
};
static const folderName_t folderNames[] =
{
	{ "lessons",	"Lessons" },
	{ "basics",		"Getting around" },
	{ "tools",		"Tools" },
	{ "things",		"Things to place" },
	{ "pieces",		"Pieces" },
	{ "play",		"Playing and building" },
	{ "panels",		"Panels" },
	{ "cards",		"Inspector cards" },
};

static int ComparePages( const int* a, const int* b )
{
	const page_t& pa = pages[*a];
	const page_t& pb = pages[*b];
	if( pa.order != pb.order )
	{
		return pa.order - pb.order;
	}
	return pa.title.Icmp( pb.title );
}

static void PageRow( const page_t& page )
{
	idStr label = page.title;
	if( page.lesson )
	{
		const int done = StepsDone( page );
		label = va( "%s  %s##%s", done == page.steps.Num() && done > 0 ? ICON_OK : ICON_LESSONS, page.title.c_str(), page.id.c_str() );
	}
	else
	{
		label = va( "%s##%s", page.title.c_str(), page.id.c_str() );
	}
	const float countWidth = page.lesson ? 44.0f * UI::Scale() : 0.0f;
	if( ImGui::Selectable( label, false, ImGuiSelectableFlags_None, ImVec2( ImGui::GetContentRegionAvail().x - countWidth, 0.0f ) ) )
	{
		Open( page.id );
	}
	if( page.lesson )
	{
		ImGui::SameLine( ImGui::GetContentRegionMax().x - countWidth + 6.0f * UI::Scale() );
		ImGui::TextDisabled( "%d/%d", StepsDone( page ), page.steps.Num() );
	}
}

// the lesson after this one: what it says, else the next by order
static const page_t* NextLesson( const page_t& lesson )
{
	if( lesson.next.Length() > 0 )
	{
		return FindPage( lesson.next );
	}
	const page_t* best = NULL;
	for( int i = 0; i < pages.Num(); i++ )
	{
		if( pages[i].lesson && pages[i].order > lesson.order && ( best == NULL || pages[i].order < best->order ) )
		{
			best = &pages[i];
		}
	}
	return best;
}

static bool LinksTo( const char* line, const page_t& page )
{
	for( const char* c = strstr( line, "](" ); c != NULL; c = strstr( c + 2, "](" ) )
	{
		const char* end = strchr( c, ')' );
		if( end != NULL && FindPage( idStr( c + 2 ).Left( ( int )( end - c - 2 ) ) ) == &page )
		{
			return true;
		}
	}
	return false;
}

// lessons that use what a page is about: they link to it
static void LessonsFor( const page_t& page, idList<int>& lessons )
{
	lessons.Clear();
	for( int i = 0; i < pages.Num(); i++ )
	{
		bool links = false;
		for( int l = 0; l < pages[i].lines.Num() && pages[i].lesson && !links; l++ )
		{
			links = LinksTo( pages[i].lines[l], page );
		}
		for( int l = 0; l < pages[i].steps.Num() && !links; l++ )
		{
			links = LinksTo( pages[i].steps[l].text, page );
		}
		if( links )
		{
			lessons.Append( i );
		}
	}
}

static void DrawContents()
{
	ImGui::PushFont( UI::Font( UI::FONT_TITLE ) );
	ImGui::TextUnformatted( "Help" );
	ImGui::PopFont();
	UI::Hint( "Pages for every part of the editor, and lessons that tick themselves off as you go. The ? buttons around the editor open the page for what they sit on." );
	ImGui::Spacing();

	// what's selected and in hand
	idList<about_t> about;
	if( aboutNow != NULL )
	{
		aboutNow( about );
	}
	if( about.Num() > 0 )
	{
		UI::SectionLabel( "Right now" );
		for( int i = 0; i < about.Num(); i++ )
		{
			const page_t* page = FindPage( about[i].page );
			if( page != NULL && ImGui::Selectable( va( "%s  %s##now%d", ICON_HELP, about[i].title.c_str(), i ) ) )
			{
				Open( page->id );
			}
		}
	}

	// the folders in their usual order, then any a project adds
	idStrList folders;
	for( int i = 0; i < ( int )( sizeof( folderNames ) / sizeof( folderNames[0] ) ); i++ )
	{
		folders.Append( folderNames[i].folder );
	}
	for( int i = 0; i < pages.Num(); i++ )
	{
		if( pages[i].folder.Length() > 0 )
		{
			folders.AddUnique( pages[i].folder );
		}
	}

	for( int f = 0; f < folders.Num(); f++ )
	{
		idList<int> inFolder;
		for( int i = 0; i < pages.Num(); i++ )
		{
			if( pages[i].folder.Icmp( folders[f] ) == 0 )
			{
				inFolder.Append( i );
			}
		}
		if( inFolder.Num() == 0 )
		{
			continue;
		}
		for( int a = 1; a < inFolder.Num(); a++ )
		{
			for( int b = a; b > 0 && ComparePages( &inFolder[b], &inFolder[b - 1] ) < 0; b-- )
			{
				const int t = inFolder[b];
				inFolder[b] = inFolder[b - 1];
				inFolder[b - 1] = t;
			}
		}
		idStr title = folders[f];
		for( int k = 0; k < ( int )( sizeof( folderNames ) / sizeof( folderNames[0] ) ); k++ )
		{
			if( title.Icmp( folderNames[k].folder ) == 0 )
			{
				title = folderNames[k].title;
			}
		}
		if( f >= ( int )( sizeof( folderNames ) / sizeof( folderNames[0] ) ) && title.Length() > 0 )
		{
			title[0] = idStr::ToUpper( title[0] );
		}
		ImGui::Spacing();
		UI::SectionLabel( title );
		for( int i = 0; i < inFolder.Num(); i++ )
		{
			PageRow( pages[inFolder[i]] );
		}
	}
}

/*
===============================================================================

	Search: a few words, or a whole question. Pages with every word come first, by where
	the words are: the title, the page's other names, a heading, the text

===============================================================================
*/

struct found_t
{
	int		page;
	int		words;			// how many of them it has
	float	score;
	int		at;				// in the page's text, for the line shown with it; -1 for none
};

// words that say nothing about the subject: "how do I make a door open"
static bool IsSmallWord( const char* word )
{
	static const char* const smallWords[] = { "a", "an", "and", "any", "are", "be", "can", "cant", "do", "does", "doesnt", "dont", "for", "get", "how", "i", "in", "into", "is", "it", "its", "make", "my", "of", "on", "or", "please", "so", "that", "the", "then", "there", "thing", "this", "to", "want", "what", "when", "where", "which", "why", "will", "with", "you" };
	for( int i = 0; i < ( int )( sizeof( smallWords ) / sizeof( smallWords[0] ) ); i++ )
	{
		if( idStr::Icmp( word, smallWords[i] ) == 0 )
		{
			return true;
		}
	}
	return false;
}

static void SearchWords( const char* text, idStrList& words )
{
	words.Clear();
	idStrList leftOut;
	idStr word;
	for( const char* c = text; ; c++ )
	{
		const bool letter = ( *c >= 'a' && *c <= 'z' ) || ( *c >= 'A' && *c <= 'Z' ) || ( *c >= '0' && *c <= '9' ) || *c == '_' || ( *c & 0x80 );
		if( letter )
		{
			word += *c;
			continue;
		}
		if( *c == '\'' )
		{
			continue;		// "can't" is "cant"
		}
		if( word.Length() > 0 )
		{
			word.ToLower();
			if( IsSmallWord( word ) )
			{
				leftOut.AddUnique( word );
			}
			else
			{
				// "doors" finds "door" too, and "lights" "lighting"
				if( word.Length() > 3 && word[word.Length() - 1] == 's' && word[word.Length() - 2] != 's' )
				{
					word.CapLength( word.Length() - 1 );
				}
				words.AddUnique( word );
			}
			word.Clear();
		}
		if( *c == '\0' )
		{
			break;
		}
	}
	if( words.Num() == 0 )
	{
		words = leftOut;
	}
}

// where a word begins one in the text; -1 when it doesn't
static int FindWord( const idStr& text, const char* word, int from = 0 )
{
	for( int at = text.Find( word, true, from ); at >= 0; at = text.Find( word, true, at + 1 ) )
	{
		const char before = at > 0 ? text[at - 1] : ' ';
		if( !( before >= 'a' && before <= 'z' ) )
		{
			return at;
		}
	}
	return -1;
}

class idSort_Found : public idSort_Quick<found_t, idSort_Found>
{
public:
	int Compare( const found_t& a, const found_t& b ) const
	{
		if( a.words != b.words )
		{
			return b.words - a.words;
		}
		return a.score == b.score ? a.page - b.page : ( a.score > b.score ? -1 : 1 );
	}
};

static void SearchPages( const char* text, idList<found_t>& found )
{
	found.Clear();
	idStrList words;
	SearchWords( text, words );
	int most = 0;
	for( int i = 0; i < pages.Num(); i++ )
	{
		const page_t& page = pages[i];
		idStr title = page.title;
		title.ToLower();
		found_t f = { i, 0, 0.0f, -1 };
		for( int w = 0; w < words.Num(); w++ )
		{
			float score = 0.0f;
			if( FindWord( title, words[w] ) >= 0 )
			{
				score += 12.0f;
			}
			for( int a = 0; a < page.aliases.Num(); a++ )
			{
				idStr alias = page.aliases[a];
				alias.ToLower();
				if( FindWord( alias, words[w] ) >= 0 )
				{
					score += 8.0f;
					break;
				}
			}
			for( int l = 0; l < page.lines.Num(); l++ )
			{
				idStr line = page.lines[l];
				line.ToLower();
				if( line.Length() > 0 && line[0] == '#' && FindWord( line, words[w] ) >= 0 )
				{
					score += 4.0f;
					break;
				}
			}
			int times = 0;
			for( int at = FindWord( page.plain, words[w] ); at >= 0 && times < 6; at = FindWord( page.plain, words[w], at + 1 ) )
			{
				// the line shown is one with a word in the text itself
				if( at > page.title.Length() && f.at < 0 )
				{
					f.at = at;
				}
				times++;
			}
			score += times * 0.7f;
			if( score > 0.0f )
			{
				f.words++;
				f.score += score;
			}
		}
		if( f.words > 0 )
		{
			// words right beside each other say more: "trigger zone"
			for( int w = 1; w < words.Num(); w++ )
			{
				const int at = page.plain.Find( va( "%s %s", words[w - 1].c_str(), words[w].c_str() ) );
				if( at >= 0 )
				{
					f.score += 5.0f;
					f.at = at > page.title.Length() ? at : f.at;
				}
			}
			most = Max( most, f.words );
			found.Append( f );
		}
	}
	// only the pages with the most of the words
	for( int i = found.Num() - 1; i >= 0; i-- )
	{
		if( found[i].words < most )
		{
			found.RemoveIndex( i );
		}
	}
	found.SortWithTemplate( idSort_Found() );
}

// the words around a place in a page's text
static idStr Around( const page_t& page, int at )
{
	int from = at;
	while( from > 0 && at - from < 60 && !( page.words[from - 1] == ' ' && from > 1 && page.words[from - 2] == '.' ) )
	{
		from--;
	}
	while( from > 0 && from < at && page.words[from - 1] != ' ' )
	{
		from++;
	}
	int to = Min( from + 130, page.words.Length() );
	while( to < page.words.Length() && page.words[to] != ' ' )
	{
		to++;
	}
	idStr text = page.words.Mid( from, to - from );
	return to < page.words.Length() ? text + "..." : text;
}

static void DrawSearchResults()
{
	idList<found_t> found;
	SearchPages( searchText, found );
	for( int i = 0; i < found.Num(); i++ )
	{
		const page_t& page = pages[found[i].page];
		PageRow( page );
		if( found[i].at >= 0 && i < 12 )
		{
			DrawInline( Around( page, found[i].at ), UI::Font( UI::FONT_SMALL ), ImGui::ColorConvertFloat4ToU32( UI::Muted() ), 12.0f * UI::Scale() );
			ImGui::Dummy( ImVec2( 0.0f, 4.0f * UI::Scale() ) );
		}
	}
	if( found.Num() == 0 )
	{
		UI::Hint( "Nothing found. Try another word, or look at the page called How do I...?" );
		const page_t* page = FindPage( "basics/how-do-i" );
		if( page != NULL )
		{
			PageRow( *page );
		}
	}
}

void PrintSearch( const char* words )
{
	Load();
	idList<found_t> found;
	SearchPages( words, found );
	common->Printf( "help search %s: %d pages\n", words, found.Num() );
	for( int i = 0; i < found.Num() && i < 5; i++ )
	{
		common->Printf( "help search %d: %s\n", i + 1, pages[found[i].page].id.c_str() );
	}
}

static int CheckLinks( const page_t& page, const char* line )
{
	int wrong = 0;
	for( const char* c = strstr( line, "](" ); c != NULL; c = strstr( c + 2, "](" ) )
	{
		const char* end = strchr( c, ')' );
		const idStr target = end != NULL ? idStr( c + 2 ).Left( ( int )( end - c - 2 ) ) : idStr();
		if( target.Icmpn( "http", 4 ) == 0 || FindPage( target ) != NULL )
		{
			continue;
		}
		if( target.Icmpn( "pictures/", 9 ) == 0 && fileSystem->ReadFile( va( "editor/help/%s", target.c_str() ), NULL, NULL ) > 0 )
		{
			continue;
		}
		common->Printf( "help problem: %s: nothing called %s\n", page.id.c_str(), target.c_str() );
		wrong++;
	}
	return wrong;
}

void PrintCheck()
{
	Reload();
	int wrong = 0;
	int lessons = 0;
	for( int i = 0; i < pages.Num(); i++ )
	{
		const page_t& page = pages[i];
		for( int l = 0; l < page.lines.Num(); l++ )
		{
			wrong += CheckLinks( page, page.lines[l] );
		}
		for( int s = 0; s < page.steps.Num(); s++ )
		{
			wrong += CheckLinks( page, page.steps[s].text );
			if( page.steps[s].check.IsEmpty() )
			{
				common->Printf( "help problem: %s: step %d never ticks itself off\n", page.id.c_str(), s + 1 );
				wrong++;
			}
		}
		if( page.next.Length() > 0 && FindPage( page.next ) == NULL )
		{
			common->Printf( "help problem: %s: no lesson %s to go on to\n", page.id.c_str(), page.next.c_str() );
			wrong++;
		}
		if( page.lesson )
		{
			const page_t* next = NextLesson( page );
			common->Printf( "help lesson %s: then %s\n", page.id.c_str(), next != NULL ? next->id.c_str() : "nothing" );
			lessons++;
		}
		// two pages with one name: one of them never opens by it
		for( int a = 0; a < page.aliases.Num(); a++ )
		{
			if( FindPage( page.aliases[a] ) != &page )
			{
				common->Printf( "help problem: %s: %s is another page's name too (%s)\n", page.id.c_str(), page.aliases[a].c_str(), FindPage( page.aliases[a] )->id.c_str() );
				wrong++;
			}
		}
	}
	common->Printf( "help: %d pages, %d lessons, %d problems\n", pages.Num(), lessons, wrong );
}

static void DrawPage( page_t& page )
{
	ImGui::PushFont( UI::Font( UI::FONT_TITLE ) );
	ImGui::TextWrapped( "%s", page.title.c_str() );
	ImGui::PopFont();

	if( page.lesson )
	{
		const int done = StepsDone( page );
		const bool active = editor_lesson.GetString() == page.id;
		ImGui::PushStyleColor( ImGuiCol_PlotHistogram, UI::Accent() );
		ImGui::ProgressBar( page.steps.Num() > 0 ? done / ( float )page.steps.Num() : 0.0f, ImVec2( -FLT_MIN, 6.0f * UI::Scale() ), "" );
		ImGui::PopStyleColor();
		ImGui::TextDisabled( "%d of %d done%s", done, page.steps.Num(), active ? "" : "  (not under way)" );
		ImGui::SameLine();
		if( !active && ImGui::SmallButton( ICON_PLAY "  Carry on with this one" ) )
		{
			editor_lesson.SetString( page.id );
		}
		else if( active && done > 0 )
		{
			if( ImGui::SmallButton( ICON_UNDO "  Start over" ) )
			{
				ResetLesson( page );
			}
		}
		ImGui::Spacing();
	}
	else
	{
		ImGui::Spacing();
	}

	DrawBody( page );

	if( page.lesson && NextStep( page ) < 0 && page.steps.Num() > 0 )
	{
		ImGui::Spacing();
		ImGui::TextColored( UI::Good(), ICON_OK "  Lesson done. Well done!" );
		const page_t* next = NextLesson( page );
		if( next != NULL )
		{
			if( UI::ColorButton( va( "Next lesson: %s", next->title.c_str() ), UI::Accent() ) )
			{
				Open( next->id );
			}
		}
	}
	if( !page.lesson )
	{
		idList<int> lessons;
		LessonsFor( page, lessons );
		if( lessons.Num() > 0 )
		{
			ImGui::Spacing();
			UI::SectionLabel( "Learn it by doing" );
			for( int i = 0; i < lessons.Num(); i++ )
			{
				PageRow( pages[lessons[i]] );
			}
		}
	}
}

void Draw()
{
	Load();
	if( focusRequest )
	{
		focusRequest = false;
		ImGui::SetNextWindowFocus();
	}
	ImGui::SetNextWindowSize( ImVec2( 380.0f * UI::Scale(), 520.0f * UI::Scale() ), ImGuiCond_FirstUseEver );
	panelShown = ImGui::Begin( WINDOW_HELP, &visible );
	if( !panelShown )
	{
		ImGui::End();
		return;
	}

	// back, contents, search
	ImGui::BeginDisabled( history.Num() == 0 );
	if( UI::IconButton( "back", ICON_TURN_LEFT, "Back" ) && history.Num() > 0 )
	{
		current = history[history.Num() - 1];
		history.RemoveIndex( history.Num() - 1 );
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if( UI::IconButton( "contents", ICON_BOOK, "Contents", current.Length() == 0 && searchText[0] == '\0' ) )
	{
		searchText[0] = '\0';
		if( current.Length() > 0 )
		{
			history.Append( current );
			current.Clear();
		}
	}
	ImGui::SameLine();
	UI::SearchField( "##helpsearch", searchText, sizeof( searchText ), "Search help" );
	ImGui::Separator();

	ImGui::BeginChild( "helppage", ImVec2( 0, 0 ), false );
	if( searchText[0] != '\0' )
	{
		DrawSearchResults();
	}
	else
	{
		page_t* page = FindPage( current );
		if( page != NULL )
		{
			DrawPage( *page );
		}
		else
		{
			DrawContents();
		}
	}
	ImGui::EndChild();
	ImGui::End();
}

void DrawLessonStrip( const ImVec2& topRight )
{
	page_t* lesson = ActiveLesson();
	if( lesson == NULL )
	{
		return;
	}
	const int next = NextStep( *lesson );
	const bool justDone = next < 0 && completedTime > 0 && Sys_Milliseconds() - completedTime < 8000;
	if( ( next < 0 && !justDone ) || ( visible && panelShown ) )
	{
		return;
	}

	const float pad = 10.0f * UI::Scale();
	ImGui::SetNextWindowPos( ImVec2( topRight.x - pad, topRight.y + pad ), ImGuiCond_Always, ImVec2( 1.0f, 0.0f ) );
	ImGui::SetNextWindowSize( ImVec2( 300.0f * UI::Scale(), 0.0f ) );
	ImGui::SetNextWindowBgAlpha( 0.94f );
	ImGui::PushStyleVar( ImGuiStyleVar_WindowRounding, 10.0f * UI::Scale() );
	ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( 10.0f * UI::Scale(), 8.0f * UI::Scale() ) );
	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
								   ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_AlwaysAutoResize;
	if( ImGui::Begin( "##lessonstrip", NULL, flags ) )
	{
		ImGui::TextColored( UI::Accent(), ICON_LESSONS );
		ImGui::SameLine();
		ImGui::PushFont( UI::Font( UI::FONT_BOLD ) );
		ImGui::TextUnformatted( lesson->title );
		ImGui::PopFont();
		ImGui::SameLine();
		ImGui::TextDisabled( "%d/%d", StepsDone( *lesson ), lesson->steps.Num() );
		if( justDone )
		{
			ImGui::TextColored( UI::Good(), ICON_OK "  Lesson done!" );
		}
		else
		{
			ImGui::PushTextWrapPos( 0.0f );
			ImGui::TextUnformatted( PlainText( lesson->steps[next].text ) );
			ImGui::PopTextWrapPos();
			if( lesson->steps[next].show.Length() > 0 && showMe != NULL )
			{
				if( ImGui::SmallButton( ICON_EYE "  Show me" ) )
				{
					showMe( lesson->steps[next].show );
				}
				ImGui::SameLine();
			}
			if( ImGui::SmallButton( ICON_BOOK "  Open" ) )
			{
				Open( lesson->id );
			}
			ImGui::SameLine();
			if( ImGui::SmallButton( ICON_CLOSE "  Stop" ) )
			{
				editor_lesson.SetString( "" );
			}
			UI::Tip( "Stop this lesson (it remembers where you got to)" );
		}
	}
	ImGui::End();
	ImGui::PopStyleVar( 2 );
}

} // namespace Help
} // namespace DaedalusEditor

#endif // DAEDALUS_EDITOR
